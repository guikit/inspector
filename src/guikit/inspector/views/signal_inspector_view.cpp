#include "guikit/inspector/views/signal_inspector_view.hpp"

#include "guikit/core.hpp"
#include "keel/atomic.h"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/smart_ptr.h"

#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
#include "keel/audiodevice.h"
#endif

namespace guikit::inspector {

struct SignalInspectorView::AudioPlayerState {
    struct SharedClip {
        keel::Array<keel::f32> planar{};
        keel::u32 channels = 0u;
        keel::u32 totalFrames = 0u;
        keel::f64 clipSampleRate = 48000.0;
        keel::u64 globalOffsetFrames = 0u;
        keel::Atomic<keel::u64> playCursorMilliFrames{0u};
        keel::Atomic<keel::u32> active{0u};
    };

    keel::Arc<SharedClip> clip{};
#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
    keel::audiodevice::AudioContext audioCtx{};
    keel::audiodevice::AudioStream stream{};
#endif
};

SignalInspectorView::SignalInspectorView()
    : m_player(keel::make_unique<AudioPlayerState>()) {}

SignalInspectorView::~SignalInspectorView() noexcept {
    StopPlayback();
}

void SignalInspectorView::ResetForTarget() noexcept {
    StopPlayback();
    m_selectedChannel = 0;
    m_viewStartSec = 0.0;
    m_viewDurationSec = 0.0;
    m_selection = SignalSelection{};
    m_window = InspectSignalWindow{};
    m_hasWindow = false;
    m_samplesGrid.ResetForTarget();
}

void SignalInspectorView::StopPlayback() noexcept {
    if (!m_player) {
        return;
    }
    if (m_player->clip) {
        m_player->clip->active.store(0u);
    }
#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
    if (m_player->stream.is_open()) {
        keel::discard(m_player->stream.stop());
        m_player->stream.close();
    }
#endif
}

bool SignalInspectorView::IsPlaying() const noexcept {
    if (!m_player || !m_player->clip) {
        return false;
    }
#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
    return m_player->clip->active.load() != 0u && m_player->stream.is_running();
#else
    return false;
#endif
}

void SignalInspectorView::StartOrTogglePlayback(const InspectSignalMeta& meta) {
    if (IsPlaying()) {
        StopPlayback();
        return;
    }
    StopPlayback();
#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
    if (!m_hasWindow || m_window.frameCount == 0u || m_window.channels == 0u) {
        return;
    }
    if (!m_player->audioCtx.is_valid()) {
        auto ctxRes = keel::audiodevice::AudioContext::create();
        if (!ctxRes) {
            return;
        }
        m_player->audioCtx = keel::move(ctxRes.value());
    }

    auto devRes = m_player->audioCtx.default_output_device();
    if (!devRes || devRes.value().output_channels == 0u) {
        return;
    }
    const keel::u32 hwOutCh = devRes.value().output_channels < 2u ? 1u : 2u;
    const keel::u32 hwRate = devRes.value().preferred_sample_rate > 0u
        ? devRes.value().preferred_sample_rate
        : 48000u;

    keel::u32 subStart = 0u;
    keel::u32 subEnd = m_window.frameCount;
    if (m_selection.active && m_selection.DurationSec() > 0.005 && meta.sampleRate > 1.0) {
        const keel::u64 selStartGlobal = keel::as<keel::u64>(
            keel::max(0.0, m_selection.MinTimeSec() * meta.sampleRate)
        );
        const keel::u64 selEndGlobal = keel::as<keel::u64>(
            keel::max(0.0, m_selection.MaxTimeSec() * meta.sampleRate)
        );
        if (selEndGlobal > m_window.startFrame &&
            selStartGlobal < m_window.startFrame + m_window.frameCount) {
            const keel::u64 rel0 = selStartGlobal > m_window.startFrame ? (selStartGlobal - m_window.startFrame) : 0u;
            const keel::u64 rel1 = selEndGlobal - m_window.startFrame;
            subStart = keel::as<keel::u32>(rel0 < m_window.frameCount ? rel0 : 0u);
            subEnd = keel::as<keel::u32>(rel1 <= m_window.frameCount ? rel1 : m_window.frameCount);
        }
    }
    if (subEnd <= subStart) {
        return;
    }

    auto shared = keel::make_arc<AudioPlayerState::SharedClip>();
    shared->channels = m_window.channels;
    shared->totalFrames = subEnd;
    shared->clipSampleRate = meta.sampleRate > 1.0 ? meta.sampleRate : 48000.0;
    shared->globalOffsetFrames = m_window.startFrame;
    shared->planar = m_window.planarSamples.clone();
    shared->playCursorMilliFrames.store(keel::as<keel::u64>(subStart) * 1000ULL);
    shared->active.store(1u);

    keel::audiodevice::StreamConfig cfg{};
    cfg.output.channels = hwOutCh;
    cfg.sample_rate = hwRate;
    cfg.buffer_frames = 512u;
    cfg.format = keel::audiodevice::SampleFormat::F32;
    cfg.layout = keel::audiodevice::ChannelLayout::Planar;
    cfg.detect_rt_allocations = true;

    const keel::i32 targetCh = m_selectedChannel;
    keel::Arc<AudioPlayerState::SharedClip> cbClip = shared;
    auto streamRes = m_player->audioCtx.open_stream(
        cfg,
        [cbClip, targetCh](keel::audiodevice::ProcessContext& pctx) noexcept -> keel::audiodevice::CallbackResult {
            for (keel::u32 oc = 0u; oc < pctx.output_channels; ++oc) {
                auto dst = pctx.out_channel<keel::f32>(oc);
                for (keel::u32 f = 0u; f < pctx.frame_count; ++f) {
                    dst[f] = 0.0f;
                }
            }
            if (!cbClip || cbClip->active.load() == 0u || cbClip->totalFrames == 0u) {
                return keel::audiodevice::CallbackResult::Stop;
            }

            const keel::u64 stepMilli = keel::as<keel::u64>(
                (cbClip->clipSampleRate * 1000.0) / keel::as<keel::f64>(pctx.sample_rate > 0u ? pctx.sample_rate : 48000u)
            );
            keel::u64 curMilli = cbClip->playCursorMilliFrames.load();
            const keel::u64 endMilli = keel::as<keel::u64>(cbClip->totalFrames) * 1000ULL;
            if (curMilli >= endMilli) {
                cbClip->active.store(0u);
                return keel::audiodevice::CallbackResult::Stop;
            }

            for (keel::u32 f = 0u; f < pctx.frame_count; ++f) {
                if (curMilli >= endMilli) {
                    cbClip->playCursorMilliFrames.store(endMilli);
                    cbClip->active.store(0u);
                    return keel::audiodevice::CallbackResult::Stop;
                }
                const keel::u32 idx0 = keel::as<keel::u32>(curMilli / 1000ULL);
                const keel::u32 idx1 = (idx0 + 1u < cbClip->totalFrames) ? (idx0 + 1u) : idx0;
                const keel::f32 frac = keel::as<keel::f32>(curMilli % 1000ULL) * 0.001f;

                for (keel::u32 oc = 0u; oc < pctx.output_channels; ++oc) {
                    keel::u32 srcCh = 0u;
                    if (targetCh >= 0 && keel::as<keel::u32>(targetCh) < cbClip->channels) {
                        srcCh = keel::as<keel::u32>(targetCh);
                    } else if (oc < cbClip->channels) {
                        srcCh = oc;
                    }
                    const keel::usize base = keel::as<keel::usize>(srcCh) * cbClip->totalFrames;
                    const keel::f32 s0 = cbClip->planar[base + idx0];
                    const keel::f32 s1 = cbClip->planar[base + idx1];
                    pctx.out_channel<keel::f32>(oc)[f] = s0 + (s1 - s0) * frac;
                }
                curMilli += (stepMilli > 0u ? stepMilli : 1000ULL);
            }
            cbClip->playCursorMilliFrames.store(curMilli);
            return keel::audiodevice::CallbackResult::Continue;
        }
    );
    if (streamRes) {
        m_player->clip = keel::move(shared);
        m_player->stream = keel::move(streamRes.value());
        if (!m_player->stream.start()) {
            m_player->stream.close();
            if (m_player->clip) {
                m_player->clip->active.store(0u);
            }
        }
    }
#else
    keel::discard(meta);
#endif
}

void SignalInspectorView::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectSignalMeta& meta
) {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIODEVICE)
    const bool playing = IsPlaying();
    if (tb.Action({
            .text = playing ? "Stop" : "Play",
            .icon = playing ? Icon::Stop() : Icon::Play(),
            .active = playing,
            .tooltip = playing ? "Stop audio preview" : "Preview visible window or active selection"
        }).clicked) {
        StartOrTogglePlayback(meta);
    }
    tb.Separator();
#endif

    tb.Option(m_subMode, SignalViewSubMode::Split, {
        .text = "Split",
        .tooltip = "Synchronized Waveform + STFT Spectrogram"
    });
    tb.Option(m_subMode, SignalViewSubMode::Waveform, {
        .text = "Waveform",
        .tooltip = "Full-height Waveform analyzer"
    });
    tb.Option(m_subMode, SignalViewSubMode::Spectrogram, {
        .text = "Spectrogram",
        .tooltip = "Full-height STFT Spectrogram"
    });
    tb.Option(m_subMode, SignalViewSubMode::SamplesGrid, {
        .text = "Samples",
        .icon = Icon::Table(),
        .tooltip = "Virtualized [Frames x Channels] sample table"
    });

    if (meta.channels > 1u && m_subMode != SignalViewSubMode::SamplesGrid) {
        tb.Separator();
        tb.Option(m_selectedChannel, keel::i32{-1}, {
            .text = "All Ch",
            .tooltip = "Stack all channels synchronously"
        });
        const keel::u32 maxQuick = meta.channels < 4u ? meta.channels : 4u;
        for (keel::u32 ch = 0u; ch < maxQuick; ++ch) {
            tb.Option(m_selectedChannel, keel::as<keel::i32>(ch), {
                .text = keel::format("Ch {}", ch + 1u).as_ref()
            });
        }
    }

    if (m_subMode == SignalViewSubMode::Split || m_subMode == SignalViewSubMode::Spectrogram) {
        tb.Separator();
        tb.Option(m_fftSize, keel::u32{512u},  {.text = "512"});
        tb.Option(m_fftSize, keel::u32{1024u}, {.text = "1024"});
        tb.Option(m_fftSize, keel::u32{2048u}, {.text = "2048"});
        tb.Option(m_fftSize, keel::u32{4096u}, {.text = "4096"});
        tb.Separator();
        tb.Option(m_freqScale, FrequencyScale::Linear, {.text = "Lin Hz"});
        tb.Option(m_freqScale, FrequencyScale::Logarithmic, {.text = "Log Hz"});
    }
}

void SignalInspectorView::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSignalMeta& meta,
    bool showInternalToolbar
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
    } else if (m_syncedGen != gen) {
        m_hasWindow = false;
        m_syncedGen = gen;
    }

    const keel::f64 sr = meta.sampleRate > 1.0 ? meta.sampleRate : 48000.0;
    keel::u64 reqStartFrame = 0u;
    if (m_viewStartSec > 0.0 && meta.totalFrames > kDefaultWindowFrames) {
        const keel::u64 centerFrame = keel::as<keel::u64>(m_viewStartSec * sr);
        if (centerFrame > kDefaultWindowFrames / 4u) {
            reqStartFrame = centerFrame - kDefaultWindowFrames / 4u;
        }
        if (reqStartFrame + kDefaultWindowFrames > meta.totalFrames) {
            reqStartFrame = meta.totalFrames - kDefaultWindowFrames;
        }
    }

    bool pending = false;
    const bool needRefetch = !m_hasWindow ||
        (meta.totalFrames > kDefaultWindowFrames &&
         (reqStartFrame < m_window.startFrame ||
          reqStartFrame + kDefaultWindowFrames / 2u > m_window.startFrame + m_window.frameCount));
    if (needRefetch && meta.totalFrames > 0u) {
        InspectSignalWindow nextWin{};
        if (source.QuerySignalWindow(rootUri, path, reqStartFrame, kDefaultWindowFrames, nextWin, pending)) {
            m_window = keel::move(nextWin);
            m_hasWindow = true;
        }
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar) {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        RenderToolbarControls(tb, meta);
    }

    if (m_subMode == SignalViewSubMode::SamplesGrid) {
        InspectTensorMeta gridMeta{};
        gridMeta.dtype = InspectDType::Float32;
        gridMeta.dims.push_back(meta.totalFrames);
        gridMeta.dims.push_back(keel::as<keel::u64>(meta.channels > 0u ? meta.channels : 1u));
        gridMeta.readOnly = true;
        m_samplesGrid.Render(ui, source, rootUri, path, gridMeta, true);
        return;
    }

    if (!m_hasWindow || m_window.frameCount == 0u || m_window.channels == 0u) {
        EmptyState(ui, {
            .title = pending ? "Decoding signal stream..." : "Empty signal (0 frames)",
            .description = meta.formatLabel.as_ref(),
            .icon = Icon::LineChart()
        });
        if (pending) {
            ui.RequestRepaint(2);
        }
        return;
    }

    keel::f64 playheadSec = 0.0;
    const bool playing = IsPlaying();
    if (playing && m_player && m_player->clip) {
        const keel::u64 curFrames = m_player->clip->playCursorMilliFrames.load() / 1000ULL;
        playheadSec = keel::as<keel::f64>(m_player->clip->globalOffsetFrames + curFrames) / sr;
        ui.RequestRepaint(1);
    }

    const SignalDisplayMode dispMode =
        (m_subMode == SignalViewSubMode::Waveform)
            ? SignalDisplayMode::WaveformOnly
            : (m_subMode == SignalViewSubMode::Spectrogram ? SignalDisplayMode::SpectrogramOnly : SignalDisplayMode::Split);

    auto renderSingleChannel = [&](keel::u32 ch, bool showOverview) {
        auto scope = ui.IdScope(keel::as<keel::u64>(ch));
        keel::discard(scope);

        const keel::usize chOffset = keel::as<keel::usize>(ch) * m_window.frameCount;
        const keel::ArrayRef<keel::f32> chSamples =
            (chOffset + m_window.frameCount <= m_window.planarSamples.size())
                ? keel::ArrayRef<keel::f32>(m_window.planarSamples.data() + chOffset, m_window.frameCount)
                : keel::ArrayRef<keel::f32>{};

        keel::ArrayRef<SignalOverviewBucket> chOverview{};
        if (meta.overviewCols > 0u &&
            (keel::as<keel::usize>(ch + 1u) * meta.overviewCols) <= meta.overviewBuckets.size()) {
            chOverview = keel::ArrayRef<SignalOverviewBucket>(
                meta.overviewBuckets.data() + keel::as<keel::usize>(ch) * meta.overviewCols,
                meta.overviewCols
            );
        }

        const keel::String chName = ch < meta.channelNames.size()
            ? meta.channelNames[ch].clone()
            : keel::format("Ch {}", ch + 1u);

        SignalViewOptions svOpts{};
        svOpts.sampleRate = keel::as<keel::f32>(sr);
        svOpts.displayMode = dispMode;
        svOpts.splitRatio = m_splitRatio;
        svOpts.splitRatioBinding = m_splitRatio;
        svOpts.amplitudeScale = m_ampScale;
        svOpts.frequencyScale = m_freqScale;
        svOpts.colormap = m_colormap;
        svOpts.fftWindow = m_fftWindow;
        svOpts.fftSize = m_fftSize;
        svOpts.showOverviewBar = showOverview;
        svOpts.channelLabel = ui.AllocString(chName.as_ref());
        svOpts.selection = m_selection;
        if (playing) {
            svOpts.playheadTimeSec = playheadSec;
        }
        svOpts.totalSignalFrames = meta.totalFrames;
        svOpts.sampleWindowOffsetFrames = m_window.startFrame;
        svOpts.externalOverview = chOverview;
        svOpts.width = SizeMode::Stretch;
        svOpts.height = SizeMode::Stretch;

        const SignalViewResponse res = SignalView::Run(ui, chSamples, svOpts);
        m_viewStartSec = res.viewStartSec;
        m_viewDurationSec = res.viewEndSec - res.viewStartSec;
    };

    if (m_selectedChannel < 0 && m_window.channels > 1u) {
        const keel::u32 showChs = m_window.channels < 6u ? m_window.channels : 6u;
        for (keel::u32 ch = 0u; ch < showChs; ++ch) {
            renderSingleChannel(ch, ch == 0u);
        }
    } else {
        const keel::u32 ch = (m_selectedChannel >= 0 && keel::as<keel::u32>(m_selectedChannel) < m_window.channels)
            ? keel::as<keel::u32>(m_selectedChannel)
            : 0u;
        renderSingleChannel(ch, true);
    }

    if (pending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
