#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

// ---------------------------------------------------------------------------
// 1. Audio (`keel::audiofile`)
// ---------------------------------------------------------------------------

bool OpenAudioTarget(LoadedTarget& target) {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    auto hdrRes = target.hasFullBytesInMemory
        ? keel::audiofile::read_audio_header(target.inMemoryBytes.as_ref())
        : keel::audiofile::read_audio_header_file(target.diskPath.as_ref());
    if (!hdrRes) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to read audio stream header");
        return false;
    }
    target.audioHdr = keel::move(hdrRes.value());
    const auto& info = target.audioHdr.info;

    const keel::String extLower = LowerExtension(target.displayName.as_ref());
    const keel::String extUpper = extLower.empty()
        ? UpperBadge(keel::audiofile::audio_format_name(info.format))
        : UpperBadge(extLower.as_ref());

    InspectSignalMeta sm{};
    sm.sampleRate = info.sample_rate > 1.0 ? info.sample_rate : 48000.0;
    sm.totalFrames = info.total_frames;
    sm.channels = info.channels > 0u ? info.channels : 1u;
    sm.bitsPerSample = info.bits_per_sample > 0u ? info.bits_per_sample : 16u;
    sm.durationSec = info.duration_sec > 0.0
        ? info.duration_sec
        : (keel::as<keel::f64>(sm.totalFrames) / sm.sampleRate);
    sm.formatLabel = extUpper.clone();
    if (sm.channels == 2u) {
        sm.channelNames.push_back(keel::String::from("Left"));
        sm.channelNames.push_back(keel::String::from("Right"));
    } else {
        for (keel::u32 c = 0u; c < sm.channels; ++c) {
            sm.channelNames.push_back(keel::format("Ch {}", c + 1u));
        }
    }

    if (sm.totalFrames > 0u && sm.channels > 0u) {
        if (sm.totalFrames <= 65536u) {
            keel::audiofile::AudioDecodeOptions dopts{};
            dopts.start_frame = 0u;
            dopts.end_frame = sm.totalFrames;
            dopts.read_metadata = false;
            dopts.layout = keel::audiofile::ChannelLayout::Planar;
            auto ovRes = target.hasFullBytesInMemory
                ? keel::audiofile::decode_audio(target.inMemoryBytes.as_ref(), dopts)
                : keel::audiofile::read_audio(target.diskPath.as_ref(), dopts);
            if (ovRes && ovRes.value().frames > 0u) {
                const auto& buf = ovRes.value();
                const keel::u32 cols = buf.frames < 128u ? keel::as<keel::u32>(buf.frames) : 128u;
                sm.overviewCols = cols;
                sm.overviewBuckets.resize(keel::as<keel::usize>(sm.channels) * cols);
                const auto f64s = buf.samples_f64();
                for (keel::u32 ch = 0u; ch < sm.channels && ch < buf.channels; ++ch) {
                    const keel::usize chBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(buf.frames);
                    for (keel::u32 col = 0u; col < cols; ++col) {
                        const keel::usize f0 = (keel::as<keel::usize>(col) * keel::as<keel::usize>(buf.frames)) / cols;
                        keel::usize f1 = (keel::as<keel::usize>(col + 1u) * keel::as<keel::usize>(buf.frames)) / cols;
                        if (f1 <= f0) f1 = f0 + 1u;
                        keel::f32 lo = 1.0f;
                        keel::f32 hi = -1.0f;
                        for (keel::usize f = f0; f < f1 && f < buf.frames; ++f) {
                            const keel::f32 s = keel::as<keel::f32>(f64s[chBase + f]);
                            if (s < lo) lo = s;
                            if (s > hi) hi = s;
                        }
                        if (lo > hi) { lo = 0.0f; hi = 0.0f; }
                        sm.overviewBuckets[keel::as<keel::usize>(ch) * cols + col] = SignalOverviewBucket{lo, hi};
                    }
                }
            }
        } else if (target.audioHdr.is_seekable) {
            constexpr keel::u32 kProbeCols = 64u;
            constexpr keel::u64 kProbeFrames = 256u;
            sm.overviewCols = kProbeCols;
            sm.overviewBuckets.resize(keel::as<keel::usize>(sm.channels) * kProbeCols);
            for (keel::u32 col = 0u; col < kProbeCols; ++col) {
                const keel::u64 pStart = (keel::as<keel::u64>(col) * sm.totalFrames) / kProbeCols;
                const keel::u64 pEnd = (pStart + kProbeFrames < sm.totalFrames)
                    ? (pStart + kProbeFrames)
                    : sm.totalFrames;
                keel::audiofile::AudioDecodeOptions dopts{};
                dopts.start_frame = pStart;
                dopts.end_frame = pEnd;
                dopts.read_metadata = false;
                dopts.layout = keel::audiofile::ChannelLayout::Planar;
                auto prRes = target.hasFullBytesInMemory
                    ? keel::audiofile::decode_audio(target.inMemoryBytes.as_ref(), dopts)
                    : keel::audiofile::read_audio(target.diskPath.as_ref(), dopts);
                if (prRes && prRes.value().frames > 0u) {
                    const auto& buf = prRes.value();
                    const auto f64s = buf.samples_f64();
                    for (keel::u32 ch = 0u; ch < sm.channels && ch < buf.channels; ++ch) {
                        const keel::usize chBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(buf.frames);
                        keel::f32 lo = 1.0f;
                        keel::f32 hi = -1.0f;
                        for (keel::usize f = 0u; f < buf.frames; ++f) {
                            const keel::f32 s = keel::as<keel::f32>(f64s[chBase + f]);
                            if (s < lo) lo = s;
                            if (s > hi) hi = s;
                        }
                        if (lo > hi) { lo = 0.0f; hi = 0.0f; }
                        sm.overviewBuckets[keel::as<keel::usize>(ch) * kProbeCols + col] = SignalOverviewBucket{lo, hi};
                    }
                }
            }
        }
    }

    target.audioMeta = keel::move(sm);
    target.audioAttrs.clear();
    PushAttr(target.audioAttrs, "File", target.displayName.as_ref());
    PushAttr(target.audioAttrs, "Format", extUpper.as_ref());
    if (!info.compression_method.empty()) {
        PushAttr(target.audioAttrs, "Encoding", info.compression_method.as_ref());
    }
    PushAttr(target.audioAttrs, "SampleRateHz", FormatInspectNumber(target.audioMeta.sampleRate).as_ref());
    PushAttr(target.audioAttrs, "Channels", keel::format("{}", target.audioMeta.channels).as_ref());
    PushAttr(target.audioAttrs, "Frames", keel::format("{}", target.audioMeta.totalFrames).as_ref());
    PushAttr(target.audioAttrs, "DurationSec", keel::format("{:.3f}", target.audioMeta.durationSec).as_ref());
    PushAttr(target.audioAttrs, "BitsPerSample", keel::format("{}", target.audioMeta.bitsPerSample).as_ref());
    if (!info.metadata.title.empty()) PushAttr(target.audioAttrs, "Title", info.metadata.title.as_ref());
    if (!info.metadata.artist.empty()) PushAttr(target.audioAttrs, "Artist", info.metadata.artist.as_ref());
    if (!info.metadata.comment.empty()) PushAttr(target.audioAttrs, "Comment", info.metadata.comment.as_ref());

    target.ok = true;
    return true;
#else
    target.ok = false;
    target.errorMsg = keel::String::from("Audio format support not compiled in");
    return false;
#endif
}

InspectNodeSnapshot ComputeAudioNode(const LoadedTarget& target) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    snap.ok = true;
    snap.kind = InspectNodeKind::Signal;
    snap.title = target.displayName.clone();
    snap.formatBadge = target.audioMeta.formatLabel.clone();
    snap.viewMask = InspectViewMask::Signal | InspectViewMask::Tensor | InspectViewMask::Container | InspectViewMask::Hex;
    snap.signal = target.audioMeta.Clone();
    snap.tensor.dtype = InspectDType::Float32;
    snap.tensor.dims.push_back(target.audioMeta.totalFrames);
    snap.tensor.dims.push_back(keel::as<keel::u64>(target.audioMeta.channels));
    snap.tensor.readOnly = true;
    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    snap.attributes.reserve(target.audioAttrs.size());
    for (keel::usize i = 0u; i < target.audioAttrs.size(); ++i) {
        snap.attributes.push_back(target.audioAttrs[i].Clone());
    }
    snap.subtitle = keel::format(
        "{} ch @ {:.0f} Hz ({:.2f} s, {}-bit)",
        target.audioMeta.channels,
        target.audioMeta.sampleRate,
        target.audioMeta.durationSec,
        target.audioMeta.bitsPerSample
    );
#else
    keel::discard(target);
#endif
    return snap;
}

bool ComputeAudioTensorTile(
    LoadedTarget& target,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
) {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    const keel::u64 totalFrames = target.audioMeta.totalFrames;
    const keel::u64 totalChs = keel::as<keel::u64>(target.audioMeta.channels > 0u ? target.audioMeta.channels : 1u);
    const bool transposed = (slice.rowDim == 1u && slice.colDim == 0u);
    const keel::u64 maxRows = transposed ? totalChs : totalFrames;
    const keel::u64 maxCols = transposed ? totalFrames : totalChs;
    if (startRow >= maxRows || startCol >= maxCols) {
        outTile = InspectTensorTile{};
        return true;
    }
    const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
    const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);
    const keel::u64 fStart = transposed ? startCol : startRow;
    const keel::u64 fCount = transposed ? cCnt : rCnt;

    keel::audiofile::AudioDecodeOptions dopts{};
    dopts.start_frame = fStart;
    dopts.end_frame = fStart + fCount;
    dopts.read_metadata = false;
    dopts.layout = keel::audiofile::ChannelLayout::Interleaved;
    auto audRes = target.hasFullBytesInMemory
        ? keel::audiofile::decode_audio(target.inMemoryBytes.as_ref(), dopts)
        : keel::audiofile::read_audio(target.diskPath.as_ref(), dopts);
    if (!audRes) return false;
    const auto& buf = audRes.value();
    const auto src = buf.samples_f64();

    outTile = InspectTensorTile{};
    outTile.startRow = startRow;
    outTile.startCol = startCol;
    outTile.rowCount = rCnt;
    outTile.colCount = cCnt;
    outTile.realValues.resize(keel::as<keel::usize>(rCnt) * cCnt);
    for (keel::u32 r = 0u; r < rCnt; ++r) {
        for (keel::u32 c = 0u; c < cCnt; ++c) {
            const keel::u64 fRel = transposed ? keel::as<keel::u64>(c) : keel::as<keel::u64>(r);
            const keel::u64 chIdx = transposed ? (startRow + r) : (startCol + c);
            keel::f64 val = 0.0;
            if (fRel < buf.frames && chIdx < buf.channels) {
                val = src[keel::as<keel::usize>(fRel) * buf.channels + keel::as<keel::usize>(chIdx)];
            }
            outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] = val;
        }
    }
    return true;
#else
    keel::discard(target);
    keel::discard(slice);
    keel::discard(startRow);
    keel::discard(startCol);
    keel::discard(rowCount);
    keel::discard(colCount);
    keel::discard(outTile);
    return false;
#endif
}

bool ComputeAudioSignalWindow(
    LoadedTarget& target,
    keel::u64 startFrame,
    keel::u32 frameCount,
    InspectSignalWindow& outWindow
) {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    const keel::u64 totalFrames = target.audioMeta.totalFrames;
    if (startFrame >= totalFrames || frameCount == 0u) {
        outWindow = InspectSignalWindow{};
        return true;
    }
    const keel::u64 endFrame = (startFrame + frameCount > totalFrames)
        ? totalFrames
        : (startFrame + frameCount);
    keel::audiofile::AudioDecodeOptions dopts{};
    dopts.start_frame = startFrame;
    dopts.end_frame = endFrame;
    dopts.read_metadata = false;
    dopts.layout = keel::audiofile::ChannelLayout::Planar;
    auto audRes = target.hasFullBytesInMemory
        ? keel::audiofile::decode_audio(target.inMemoryBytes.as_ref(), dopts)
        : keel::audiofile::read_audio(target.diskPath.as_ref(), dopts);
    if (!audRes) return false;
    const auto& buf = audRes.value();
    const keel::usize nSamples = buf.sample_count();
    outWindow = InspectSignalWindow{};
    outWindow.startFrame = startFrame;
    outWindow.frameCount = keel::as<keel::u32>(buf.frames);
    outWindow.channels = buf.channels;
    outWindow.planarSamples.resize(nSamples);
    if (buf.sample_type == keel::audiofile::SampleFormat::F64) {
        const auto src = buf.samples_f64();
        for (keel::usize i = 0u; i < nSamples; ++i) {
            outWindow.planarSamples[i] = keel::as<keel::f32>(src[i]);
        }
    } else if (buf.sample_type == keel::audiofile::SampleFormat::F32) {
        const auto src = buf.samples_f32();
        for (keel::usize i = 0u; i < nSamples; ++i) {
            outWindow.planarSamples[i] = src[i];
        }
    }
    return true;
#else
    keel::discard(target);
    keel::discard(startFrame);
    keel::discard(frameCount);
    keel::discard(outWindow);
    return false;
#endif
}

// ---------------------------------------------------------------------------
// 2. Raster Images (`keel::imagefile`)
// ---------------------------------------------------------------------------

bool OpenImageTarget(LoadedTarget& target) {
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
    auto infoRes = target.hasFullBytesInMemory
        ? keel::imagefile::peek_image(target.inMemoryBytes.as_ref())
        : keel::imagefile::peek_image_file(target.diskPath.as_ref());
    if (!infoRes) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to inspect image header");
        return false;
    }
    target.imgInfo = infoRes.value();
    target.ok = true;
    return true;
#else
    target.ok = false;
    target.errorMsg = keel::String::from("Image format support not compiled in");
    return false;
#endif
}

InspectNodeSnapshot ComputeImageNode(const LoadedTarget& target) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
    snap.ok = true;
    snap.kind = InspectNodeKind::Image;
    snap.title = target.displayName.clone();
    const keel::String ext = LowerExtension(target.displayName.as_ref());
    snap.formatBadge = ext.empty() ? keel::String::from("IMAGE") : UpperBadge(ext.as_ref());
    snap.viewMask = InspectViewMask::Image | InspectViewMask::Tensor | InspectViewMask::Container | InspectViewMask::Hex;
    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);

    auto& im = snap.image;
    im.width = target.imgInfo.width;
    im.height = target.imgInfo.height;
    im.channels = target.imgInfo.channels > 0u ? target.imgInfo.channels : 1u;
    im.pageCount = target.imgInfo.page_count > 0u ? target.imgInfo.page_count : 1u;
    im.bitsPerSample = target.imgInfo.bits_per_sample > 0u ? target.imgInfo.bits_per_sample : 8u;
    if (target.imgInfo.sample_type == keel::imagefile::SampleType::F32 ||
        target.imgInfo.sample_type == keel::imagefile::SampleType::F64) {
        im.sampleFormat = ImageSampleFormat::Float32;
        snap.tensor.dtype = InspectDType::Float32;
    } else if (im.bitsPerSample > 8u && !target.imgInfo.has_palette) {
        im.sampleFormat = ImageSampleFormat::UInt16;
        snap.tensor.dtype = InspectDType::UInt16;
    } else {
        im.sampleFormat = ImageSampleFormat::UInt8;
        snap.tensor.dtype = InspectDType::UInt8;
        if (target.imgInfo.has_palette && im.channels < 3u) {
            im.channels = 3u;
        }
    }
    im.formatLabel = snap.formatBadge.clone();
    im.colorSpaceLabel = keel::String::from(
        im.channels == 1u ? "Grayscale" : (im.channels == 3u ? "RGB" : "RGBA")
    );

    snap.tensor.dims.push_back(keel::as<keel::u64>(im.height));
    snap.tensor.dims.push_back(keel::as<keel::u64>(im.width));
    if (im.channels > 1u) {
        snap.tensor.dims.push_back(keel::as<keel::u64>(im.channels));
    }
    if (im.pageCount > 1u) {
        snap.tensor.dims.push_back(keel::as<keel::u64>(im.pageCount));
    }
    snap.tensor.readOnly = true;
    snap.subtitle = keel::format(
        "{}x{} ({}-bit {}, {} page{})",
        im.width,
        im.height,
        im.bitsPerSample,
        im.colorSpaceLabel.as_ref(),
        im.pageCount,
        im.pageCount == 1u ? "" : "s"
    );

    PushAttr(snap.attributes, "Dimensions", keel::format("{} x {}", im.width, im.height).as_ref());
    PushAttr(snap.attributes, "Channels", keel::format("{}", im.channels).as_ref());
    PushAttr(snap.attributes, "BitsPerSample", keel::format("{}", im.bitsPerSample).as_ref());
    PushAttr(snap.attributes, "Pages", keel::format("{}", im.pageCount).as_ref());
    PushAttr(snap.attributes, "ExifOrientation", keel::format("{}", target.imgInfo.exif_orientation).as_ref());
#else
    keel::discard(target);
#endif
    return snap;
}

bool ComputeRasterImagePlane(
    LoadedTarget& target,
    keel::u32 pageIndex,
    keel::u64 generation,
    InspectImagePlane& outPlane
) {
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
    keel::imagefile::ImageDecodeOptions opts{};
    opts.page = pageIndex < target.imgInfo.page_count ? pageIndex : 0u;
    opts.expand_indexed = true;
    opts.apply_exif_orientation = true;
    auto imgRes = target.hasFullBytesInMemory
        ? keel::imagefile::decode_image(target.inMemoryBytes.as_ref(), opts)
        : keel::imagefile::read_image(target.diskPath.as_ref(), opts);
    if (!imgRes) return false;
    auto img = keel::move(imgRes.value());
    if (img.channels == 2u) {
        auto rgbaRes = keel::imagefile::convert_to_rgba8(img.view());
        if (!rgbaRes) return false;
        img = keel::move(rgbaRes.value());
    }

    outPlane = InspectImagePlane{};
    outPlane.pageIndex = opts.page;
    outPlane.width = img.width;
    outPlane.height = img.height;
    outPlane.channels = img.channels;
    outPlane.generation = (generation << 16u) ^ keel::as<keel::u64>(opts.page + 1u);

    const keel::usize sampleTotal = keel::as<keel::usize>(img.width) * img.height * img.channels;
    using ST = keel::imagefile::SampleType;
    if (img.sample_type == ST::U8) {
        outPlane.sampleFormat = ImageSampleFormat::UInt8;
        outPlane.u8Pixels = keel::move(img.pixels);
        outPlane.dataMin = 0.0f;
        outPlane.dataMax = 255.0f;
    } else if (img.sample_type == ST::U16) {
        outPlane.sampleFormat = ImageSampleFormat::UInt16;
        outPlane.u16Pixels.resize(sampleTotal);
        const auto* src = reinterpret_cast<const keel::u16*>(img.pixels.data());
        keel::u16 lo = 65535u;
        keel::u16 hi = 0u;
        for (keel::usize i = 0u; i < sampleTotal; ++i) {
            outPlane.u16Pixels[i] = src[i];
            if (src[i] < lo) lo = src[i];
            if (src[i] > hi) hi = src[i];
        }
        outPlane.dataMin = keel::as<keel::f32>(lo);
        outPlane.dataMax = keel::as<keel::f32>(hi);
    } else {
        outPlane.sampleFormat = ImageSampleFormat::Float32;
        outPlane.f32Pixels.resize(sampleTotal);
        keel::f32 lo = 1.0e30f;
        keel::f32 hi = -1.0e30f;
        for (keel::usize i = 0u; i < sampleTotal; ++i) {
            keel::f32 v = 0.0f;
            if (img.sample_type == ST::F32) {
                v = reinterpret_cast<const keel::f32*>(img.pixels.data())[i];
            } else if (img.sample_type == ST::F64) {
                v = keel::as<keel::f32>(reinterpret_cast<const keel::f64*>(img.pixels.data())[i]);
            } else if (img.sample_type == ST::I16) {
                v = keel::as<keel::f32>(reinterpret_cast<const keel::i16*>(img.pixels.data())[i]);
            } else if (img.sample_type == ST::U32) {
                v = keel::as<keel::f32>(reinterpret_cast<const keel::u32*>(img.pixels.data())[i]);
            } else if (img.sample_type == ST::I32) {
                v = keel::as<keel::f32>(reinterpret_cast<const keel::i32*>(img.pixels.data())[i]);
            } else if (img.sample_type == ST::I8) {
                v = keel::as<keel::f32>(reinterpret_cast<const keel::i8*>(img.pixels.data())[i]);
            }
            outPlane.f32Pixels[i] = v;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        outPlane.dataMin = sampleTotal > 0u ? lo : 0.0f;
        outPlane.dataMax = sampleTotal > 0u ? hi : 1.0f;
    }
    return true;
#else
    keel::discard(target);
    keel::discard(pageIndex);
    keel::discard(generation);
    keel::discard(outPlane);
    return false;
#endif
}

// ---------------------------------------------------------------------------
// 3. DICOM (`keel::dicom`)
// ---------------------------------------------------------------------------

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
namespace {

void AppendDicomElementTags(
    const keel::dicom::Dataset& ds,
    keel::Array<InspectAttribute>& outTags
) {
    for (keel::usize i = 0u; i < ds.elements.size(); ++i) {
        const auto& el = ds.elements[i];
        if (el.tag.group == 0x7FE0u && el.tag.element == 0x0010u) {
            InspectAttribute px{};
            px.tagText = keel::String::from("(7FE0,0010)");
            px.key = keel::String::from("PixelData");
            px.vrText = keel::String::from(keel::dicom::vr_to_string(el.vr));
            px.valueText = keel::format("<{} bytes pixel payload>", el.raw_length);
            outTags.push_back(keel::move(px));
            continue;
        }
        InspectAttribute attr{};
        attr.tagText = keel::format("({:04X},{:04X})", el.tag.group, el.tag.element);
        if (const auto* dict = keel::dicom::lookup_tag(el.tag)) {
            attr.key = keel::String::from(dict->keyword);
        } else if (el.tag.is_private()) {
            attr.key = keel::String::from("PrivateTag");
        } else {
            attr.key = attr.tagText.clone();
        }
        attr.vrText = keel::String::from(keel::dicom::vr_to_string(el.vr));
        attr.valueText = keel::dicom::element_to_string(el);
        if (attr.valueText.size() > 160u) {
            keel::String trunc = keel::String::from(attr.valueText.as_ref().substr(0u, 157u));
            trunc.append("...");
            attr.valueText = keel::move(trunc);
        }
        outTags.push_back(keel::move(attr));
    }
}

void PopulateDicomMetadata(LoadedTarget& target) {
    using keel::dicom::Tag;
    const auto& ds = target.dicomDoc.dataset;
    auto& meta = target.dicomMeta;
    meta = InspectImageMeta{};
    meta.isDicom = true;
    meta.formatLabel = keel::String::from("DICOM");
    meta.sampleFormat = ImageSampleFormat::Float32;
    meta.height = ds.get_u32(Tag{0x0028u, 0x0010u}).value_or(0u);
    meta.width = ds.get_u32(Tag{0x0028u, 0x0011u}).value_or(0u);
    meta.channels = ds.get_u32(Tag{0x0028u, 0x0002u}).value_or(1u);
    meta.pageCount = ds.get_u32(Tag{0x0028u, 0x0008u}).value_or(1u);
    if (meta.pageCount == 0u) {
        meta.pageCount = 1u;
    }
    meta.bitsPerSample = keel::as<keel::u16>(ds.get_u32(Tag{0x0028u, 0x0101u}).value_or(16u));

    meta.modality = ds.get_string(Tag{0x0008u, 0x0060u}).value_or(keel::String::from("OT"));
    meta.patientName = ds.get_string(Tag{0x0010u, 0x0010u}).value_or(keel::String{});
    meta.patientId = ds.get_string(Tag{0x0010u, 0x0020u}).value_or(keel::String{});
    meta.studyDescription = ds.get_string(Tag{0x0008u, 0x1030u}).value_or(keel::String{});
    meta.seriesDescription = ds.get_string(Tag{0x0008u, 0x103Eu}).value_or(keel::String{});
    meta.colorSpaceLabel = ds.get_string(Tag{0x0028u, 0x0004u}).value_or(keel::String::from("MONOCHROME2"));
    meta.transferSyntaxLabel = keel::String::from(keel::dicom::transfer_syntax_uid(target.dicomDoc.transfer_syntax));

    const auto spacing = ds.get_f64_array(Tag{0x0028u, 0x0030u});
    if (spacing.size() >= 2u) {
        meta.pixelSpacingRowMm = spacing[0];
        meta.pixelSpacingColMm = spacing[1];
    }
    meta.sliceThicknessMm = ds.get_f64(Tag{0x0018u, 0x0050u}).value_or(0.0);

    const auto interceptOpt = ds.get_f64(Tag{0x0028u, 0x1052u});
    const auto slopeOpt = ds.get_f64(Tag{0x0028u, 0x1053u});
    if (interceptOpt.has_value() || slopeOpt.has_value()) {
        meta.hasRescale = true;
        meta.rescaleIntercept = interceptOpt.value_or(0.0);
        meta.rescaleSlope = slopeOpt.value_or(1.0);
        if (meta.rescaleSlope == 0.0) {
            meta.rescaleSlope = 1.0;
        }
    }
    if (meta.modality.as_ref().trim() == "CT" || meta.hasRescale) {
        meta.unitLabel = keel::String::from("HU");
    }

    const auto wcArr = ds.get_f64_array(Tag{0x0028u, 0x1050u});
    const auto wwArr = ds.get_f64_array(Tag{0x0028u, 0x1051u});
    if (!wcArr.empty() && !wwArr.empty() && wwArr[0] > 0.0) {
        meta.hasDefaultWindow = true;
        meta.defaultWindowCenter = keel::as<keel::f32>(wcArr[0]);
        meta.defaultWindowWidth = keel::as<keel::f32>(wwArr[0]);
        InspectWindowPreset hdrPreset{};
        hdrPreset.label = keel::String::from("DICOM Header");
        hdrPreset.windowWidth = meta.defaultWindowWidth;
        hdrPreset.windowCenter = meta.defaultWindowCenter;
        meta.presets.push_back(keel::move(hdrPreset));
    }

    if (meta.modality.as_ref().trim() == "CT" || meta.hasRescale) {
        auto addPreset = [&](keel::StringRef lbl, keel::f32 ww, keel::f32 wc) {
            InspectWindowPreset p{};
            p.label = keel::String::from(lbl);
            p.windowWidth = ww;
            p.windowCenter = wc;
            meta.presets.push_back(keel::move(p));
        };
        addPreset("Brain", 80.0f, 40.0f);
        addPreset("Abdomen", 400.0f, 50.0f);
        addPreset("Lung", 1500.0f, -600.0f);
        addPreset("Bone", 2000.0f, 400.0f);
        addPreset("Mediastinum", 350.0f, 50.0f);
    }

    target.dicomTags.clear();
    AppendDicomElementTags(target.dicomDoc.meta, target.dicomTags);
    AppendDicomElementTags(target.dicomDoc.dataset, target.dicomTags);
}

bool EnsureDicomPixels(LoadedTarget& target) {
    if (target.dicomPixelsDecoded) {
        return !target.dicomPixels.empty();
    }
    target.dicomPixelsDecoded = true;
    auto pxRes = keel::dicom::decode_dicom_pixels(target.dicomDoc);
    if (!pxRes) {
        return false;
    }
    target.dicomPixels = keel::move(pxRes.value());
    if (target.dicomPixels.frames > 0u) target.dicomMeta.pageCount = target.dicomPixels.frames;
    if (target.dicomPixels.cols > 0u) target.dicomMeta.width = target.dicomPixels.cols;
    if (target.dicomPixels.rows > 0u) target.dicomMeta.height = target.dicomPixels.rows;
    return !target.dicomPixels.empty();
}

} // namespace
#endif // GUIKIT_INSPECTOR_HAS_DICOM

bool OpenDicomTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    if (!EnsureAllTargetBytes(target, virtualReader)) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to read DICOM file");
        return false;
    }
    auto docRes = keel::dicom::parse_dicom(target.inMemoryBytes.as_ref());
    if (!docRes) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to parse DICOM dataset");
        return false;
    }
    target.dicomDoc = keel::move(docRes.value());
    PopulateDicomMetadata(target);
    target.ok = true;
    return true;
#else
    keel::discard(virtualReader);
    target.ok = false;
    target.errorMsg = keel::String::from("DICOM support not compiled in");
    return false;
#endif
}

InspectNodeSnapshot ComputeDicomNode(const LoadedTarget& target) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    snap.ok = true;
    snap.kind = InspectNodeKind::Dicom;
    snap.title = !target.dicomMeta.seriesDescription.empty()
        ? target.dicomMeta.seriesDescription.clone()
        : target.displayName.clone();
    snap.formatBadge = keel::String::from("DICOM");
    snap.viewMask =
        InspectViewMask::Dicom | InspectViewMask::Image |
        InspectViewMask::Tensor | InspectViewMask::Container | InspectViewMask::Hex;
    snap.image = target.dicomMeta.Clone();
    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    snap.attributes.reserve(target.dicomTags.size());
    for (keel::usize i = 0u; i < target.dicomTags.size(); ++i) {
        snap.attributes.push_back(target.dicomTags[i].Clone());
    }
    snap.tensor.dtype = InspectDType::Float32;
    snap.tensor.dims.push_back(keel::as<keel::u64>(target.dicomMeta.height));
    snap.tensor.dims.push_back(keel::as<keel::u64>(target.dicomMeta.width));
    if (target.dicomMeta.pageCount > 1u) {
        snap.tensor.dims.push_back(keel::as<keel::u64>(target.dicomMeta.pageCount));
    }
    snap.tensor.readOnly = true;
    snap.subtitle = keel::format(
        "{} {}x{} ({} slice{}, {} tags)",
        target.dicomMeta.modality.as_ref(),
        target.dicomMeta.width,
        target.dicomMeta.height,
        target.dicomMeta.pageCount,
        target.dicomMeta.pageCount == 1u ? "" : "s",
        target.dicomTags.size()
    );
#else
    keel::discard(target);
#endif
    return snap;
}

bool ComputeDicomImagePlane(
    LoadedTarget& target,
    keel::u32 pageIndex,
    keel::u64 generation,
    InspectImagePlane& outPlane
) {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    if (!EnsureDicomPixels(target)) {
        return false;
    }
    const auto& pb = target.dicomPixels;
    const keel::u32 slice = pageIndex < pb.frames ? pageIndex : 0u;
    const keel::u32 outCh = (pb.samples_per_pixel == 3u || pb.samples_per_pixel == 4u)
        ? pb.samples_per_pixel
        : 1u;
    const keel::usize frameSamples = keel::as<keel::usize>(pb.rows) * pb.cols * outCh;
    const keel::usize srcFrameStride = keel::as<keel::usize>(pb.rows) * pb.cols * pb.samples_per_pixel;
    const keel::usize srcBase = keel::as<keel::usize>(slice) * srcFrameStride;

    outPlane = InspectImagePlane{};
    outPlane.pageIndex = slice;
    outPlane.width = pb.cols;
    outPlane.height = pb.rows;
    outPlane.channels = outCh;
    outPlane.sampleFormat = ImageSampleFormat::Float32;
    outPlane.generation = (generation << 16u) ^ keel::as<keel::u64>(slice + 1u);
    outPlane.f32Pixels.resize(frameSamples);

    const keel::f64 slope = target.dicomMeta.hasRescale ? target.dicomMeta.rescaleSlope : 1.0;
    const keel::f64 intercept = target.dicomMeta.hasRescale ? target.dicomMeta.rescaleIntercept : 0.0;
    const bool invertMonochrome1 = (target.dicomMeta.colorSpaceLabel.as_ref().trim() == "MONOCHROME1");

    keel::f32 lo = 1.0e30f;
    keel::f32 hi = -1.0e30f;
    using SF = keel::dicom::SampleFormat;
    for (keel::usize i = 0u; i < frameSamples; ++i) {
        const keel::usize sIdx = srcBase + i;
        keel::f64 raw = 0.0;
        switch (pb.sample_format) {
            case SF::U8:  raw = keel::as<keel::f64>(pb.data[sIdx]); break;
            case SF::I8:  raw = keel::as<keel::f64>(reinterpret_cast<const keel::i8*>(pb.data.data())[sIdx]); break;
            case SF::U16: raw = keel::as<keel::f64>(reinterpret_cast<const keel::u16*>(pb.data.data())[sIdx]); break;
            case SF::I16: raw = keel::as<keel::f64>(reinterpret_cast<const keel::i16*>(pb.data.data())[sIdx]); break;
            case SF::U32: raw = keel::as<keel::f64>(reinterpret_cast<const keel::u32*>(pb.data.data())[sIdx]); break;
            case SF::I32: raw = keel::as<keel::f64>(reinterpret_cast<const keel::i32*>(pb.data.data())[sIdx]); break;
        }
        const keel::f32 val = keel::as<keel::f32>(raw * slope + intercept);
        outPlane.f32Pixels[i] = val;
        if (val < lo) lo = val;
        if (val > hi) hi = val;
    }
    if (invertMonochrome1 && outCh == 1u && frameSamples > 0u) {
        for (keel::usize i = 0u; i < frameSamples; ++i) {
            outPlane.f32Pixels[i] = hi - (outPlane.f32Pixels[i] - lo);
        }
    }
    outPlane.dataMin = frameSamples > 0u ? lo : 0.0f;
    outPlane.dataMax = frameSamples > 0u ? hi : 1.0f;
    return true;
#else
    keel::discard(target);
    keel::discard(pageIndex);
    keel::discard(generation);
    keel::discard(outPlane);
    return false;
#endif
}

} // namespace guikit::inspector::detail
