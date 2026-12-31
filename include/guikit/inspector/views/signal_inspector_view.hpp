#pragma once

#include "guikit/context.hpp"
#include "guikit/graphics/colormap.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/inspector/views/tensor_inspector_view.hpp"
#include "guikit/signal/signal_view.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Sub-mode inside `SignalInspectorView`.
enum class SignalViewSubMode : keel::u8 {
    Split       = 0u, ///< Synchronized Waveform + Spectrogram
    Waveform    = 1u, ///< Full-height Waveform
    Spectrogram = 2u, ///< Full-height STFT Spectrogram
    SamplesGrid = 3u  ///< Virtualized `[Frames x Channels]` numeric grid
};

/// Standalone DAW-grade Audio & Multi-Channel Signal Inspector widget.
/// Combines `guikit::signal::SignalView` (Waveform + STFT Spectrogram), live audio preview playback
/// (when `keel::audiodevice` is enabled), and a virtualized `/Samples` `TensorInspectorView`.
class SignalInspectorView {
public:
    static constexpr keel::u32 kDefaultWindowFrames = 262144u;

    SignalInspectorView();
    ~SignalInspectorView() noexcept;

    SignalInspectorView(const SignalInspectorView&) = delete;
    SignalInspectorView& operator=(const SignalInspectorView&) = delete;

    void ResetForTarget() noexcept;
    void StopPlayback() noexcept;

    void RenderToolbarControls(
        ToolbarScope& tb,
        const InspectSignalMeta& meta
    );

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSignalMeta& meta,
        bool showInternalToolbar = false
    );

    [[nodiscard]] SignalViewSubMode SubMode() const noexcept { return m_subMode; }
    void SetSubMode(SignalViewSubMode mode) noexcept { m_subMode = mode; }

    [[nodiscard]] keel::u32 FftSize() const noexcept { return m_fftSize; }
    void SetFftSize(keel::u32 fftSize) noexcept { m_fftSize = fftSize; }

    [[nodiscard]] FftWindowType FftWindow() const noexcept { return m_fftWindow; }
    void SetFftWindow(FftWindowType win) noexcept { m_fftWindow = win; }

    [[nodiscard]] FrequencyScale FreqScale() const noexcept { return m_freqScale; }
    void SetFreqScale(FrequencyScale scale) noexcept { m_freqScale = scale; }

    [[nodiscard]] AmplitudeScale AmpScale() const noexcept { return m_ampScale; }
    void SetAmpScale(AmplitudeScale scale) noexcept { m_ampScale = scale; }

    [[nodiscard]] Colormap GetColormap() const noexcept { return m_colormap; }
    void SetColormap(Colormap cmap) noexcept { m_colormap = cmap; }

    [[nodiscard]] keel::f32 SplitRatio() const noexcept { return m_splitRatio; }
    void SetSplitRatio(keel::f32 ratio) noexcept { m_splitRatio = ratio; }

    [[nodiscard]] const SignalSelection& Selection() const noexcept { return m_selection; }
    [[nodiscard]] bool IsPlaying() const noexcept;

private:
    void StartOrTogglePlayback(const InspectSignalMeta& meta);

    struct AudioPlayerState;
    keel::UniquePtr<AudioPlayerState> m_player{};

    SignalViewSubMode m_subMode = SignalViewSubMode::Split;
    keel::i32 m_selectedChannel = 0; // -1 = All channels stacked, 0..N-1 = single channel
    keel::u32 m_fftSize = 1024u;
    FftWindowType m_fftWindow = FftWindowType::Hann;
    FrequencyScale m_freqScale = FrequencyScale::Linear;
    AmplitudeScale m_ampScale = AmplitudeScale::dBFS;
    Colormap m_colormap = Colormap::Inferno;
    keel::f32 m_splitRatio = 0.46f;

    keel::f64 m_viewStartSec = 0.0;
    keel::f64 m_viewDurationSec = 0.0;
    SignalSelection m_selection{};

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    InspectSignalWindow m_window{};
    bool m_hasWindow = false;
    TensorInspectorView m_samplesGrid{};
};

} // namespace guikit::inspector
