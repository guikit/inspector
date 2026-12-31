#include "guikit/inspector/inspect_source.hpp"

#include "keel/format.h"
#include "keel/math.h"
#include "keel/number.h"

namespace guikit::inspector {

namespace {

void CloneAttributesInto(keel::ArrayRef<InspectAttribute> src, keel::Array<InspectAttribute>& dst) {
    dst.clear();
    dst.reserve(src.size());
    for (keel::usize i = 0u; i < src.size(); ++i) {
        dst.push_back(src[i].Clone());
    }
}

keel::usize ComputeColMajorLinearIndex(
    keel::ArrayRef<keel::u64> dims,
    const InspectSliceSpec& slice,
    keel::u64 row,
    keel::u64 col
) noexcept {
    if (dims.empty()) {
        return 0u;
    }
    keel::usize linear = 0u;
    keel::usize stride = 1u;
    const keel::usize rank = dims.size();
    for (keel::usize d = 0u; d < rank; ++d) {
        keel::u64 coord = 0u;
        if (d == keel::as<keel::usize>(slice.rowDim)) {
            coord = row;
        } else if (d == keel::as<keel::usize>(slice.colDim)) {
            coord = col;
        } else if (d < slice.fixedIndices.size()) {
            coord = slice.fixedIndices[d];
        }
        if (dims[d] > 0u && coord >= dims[d]) {
            coord = dims[d] - 1u;
        }
        linear += keel::as<keel::usize>(coord) * stride;
        stride *= keel::as<keel::usize>(dims[d] > 0u ? dims[d] : 1u);
    }
    return linear;
}

void BuildSignalOverview(
    keel::ArrayRef<keel::f32> planarSamples,
    keel::u32 channels,
    keel::u64 totalFrames,
    keel::u32 overviewCols,
    keel::Array<SignalOverviewBucket>& outBuckets
) {
    outBuckets.clear();
    if (channels == 0u || totalFrames == 0u || overviewCols == 0u) {
        return;
    }
    const keel::usize totalBuckets = keel::as<keel::usize>(channels) * keel::as<keel::usize>(overviewCols);
    outBuckets.resize(totalBuckets);

    for (keel::u32 ch = 0u; ch < channels; ++ch) {
        const keel::usize chBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(totalFrames);
        for (keel::u32 b = 0u; b < overviewCols; ++b) {
            const keel::u64 f0 = (keel::as<keel::u64>(b) * totalFrames) / overviewCols;
            keel::u64 f1 = (keel::as<keel::u64>(b + 1u) * totalFrames) / overviewCols;
            if (f1 <= f0) {
                f1 = f0 + 1u;
            }
            if (f1 > totalFrames) {
                f1 = totalFrames;
            }
            keel::f32 lo = 1.0e30f;
            keel::f32 hi = -1.0e30f;
            keel::f64 sumSq = 0.0;
            keel::u64 cnt = 0u;
            for (keel::u64 f = f0; f < f1; ++f) {
                const keel::usize idx = chBase + keel::as<keel::usize>(f);
                if (idx >= planarSamples.size()) {
                    break;
                }
                const keel::f32 s = planarSamples[idx];
                if (s < lo) lo = s;
                if (s > hi) hi = s;
                sumSq += keel::as<keel::f64>(s) * keel::as<keel::f64>(s);
                ++cnt;
            }
            SignalOverviewBucket bucket{};
            if (cnt > 0u) {
                bucket.minVal = lo;
                bucket.maxVal = hi;
                bucket.rmsVal = keel::as<keel::f32>(keel::sqrt(sumSq / keel::as<keel::f64>(cnt)));
            }
            outBuckets[keel::as<keel::usize>(ch) * overviewCols + b] = bucket;
        }
    }
}

} // namespace

struct InMemoryInspectSource::Impl {
    struct NodeEntry {
        keel::String key{};
        InspectNodeSnapshot snapshot{};
        keel::Array<keel::f64> tensorColMajor{};
        keel::Array<keel::String> tableRowMajor{};
        keel::Array<keel::f32> signalPlanar{};
        keel::Array<keel::u8> imagePagesU8{};
        keel::Array<keel::f32> dicomSlicesHu{};
    };

    keel::Array<NodeEntry> entries{};
    keel::u64 generation = 1u;

    [[nodiscard]] NodeEntry* FindMut(keel::StringRef key) noexcept {
        for (keel::usize i = 0u; i < entries.size(); ++i) {
            if (entries[i].key.as_ref() == key) {
                return &entries[i];
            }
        }
        return nullptr;
    }

    [[nodiscard]] const NodeEntry* Find(keel::StringRef key) const noexcept {
        for (keel::usize i = 0u; i < entries.size(); ++i) {
            if (entries[i].key.as_ref() == key) {
                return &entries[i];
            }
        }
        return nullptr;
    }

    NodeEntry& Upsert(keel::String key) {
        if (NodeEntry* existing = FindMut(key.as_ref())) {
            *existing = NodeEntry{};
            existing->key = keel::move(key);
            return *existing;
        }
        entries.push_back(NodeEntry{});
        NodeEntry& slot = entries.back();
        slot.key = keel::move(key);
        return slot;
    }
};

InMemoryInspectSource::InMemoryInspectSource()
    : m_impl(keel::make_unique<Impl>()) {}

InMemoryInspectSource::~InMemoryInspectSource() noexcept = default;

void InMemoryInspectSource::Clear() noexcept {
    if (m_impl) {
        m_impl->entries.clear();
        ++m_impl->generation;
    }
}

void InMemoryInspectSource::BumpGeneration() noexcept {
    if (m_impl) {
        ++m_impl->generation;
    }
}

void InMemoryInspectSource::PutContainer(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectChildItem> children,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Container;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.subtitle = keel::format(
        "{} items, {} attributes",
        children.size(),
        attributes.size()
    );
    entry.snapshot.canViewAsContainer = true;
    entry.snapshot.children.reserve(children.size());
    for (keel::usize i = 0u; i < children.size(); ++i) {
        entry.snapshot.children.push_back(children[i].Clone());
    }
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutTensorF64(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::ArrayRef<keel::u64> dims,
    keel::ArrayRef<keel::f64> colMajorValues,
    bool writable,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Tensor;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from("TENSOR");
    entry.snapshot.tensor.dtype = InspectDType::Float64;
    entry.snapshot.tensor.dims.reserve(dims.size());
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        entry.snapshot.tensor.dims.push_back(dims[i]);
    }
    entry.snapshot.tensor.readOnly = !writable;
    const keel::String dimStr = FormatDimensionsText(dims);
    entry.snapshot.subtitle = keel::format("{} float64", dimStr.as_ref());
    entry.snapshot.canViewAsTensor = true;
    entry.snapshot.canViewAsContainer = !attributes.empty();

    const keel::u64 total = entry.snapshot.tensor.Numel();
    if (dims.size() <= 2u && total >= 32u) {
        const keel::u64 rows = dims.size() >= 1u ? dims[0] : 1u;
        const keel::u64 cols = dims.size() >= 2u ? dims[1] : 1u;
        const bool colFrames = rows >= cols;
        const keel::u64 frames = colFrames ? rows : cols;
        const keel::u32 chs = keel::as<keel::u32>(colFrames ? cols : rows);
        if (chs >= 1u && chs <= 16u && frames >= 32u) {
            entry.snapshot.canViewAsSignal = true;
            entry.snapshot.signal.sampleRate = 1000.0;
            entry.snapshot.signal.totalFrames = frames;
            entry.snapshot.signal.channels = chs;
            entry.snapshot.signal.bitsPerSample = 64u;
            entry.snapshot.signal.durationSec = keel::as<keel::f64>(frames) / 1000.0;
            entry.snapshot.signal.formatLabel = keel::String::from("Array Signal");
            entry.snapshot.signal.encodingLabel = keel::String::from("float64");
        }
    }
    if ((dims.size() == 2u && dims[0] >= 4u && dims[1] >= 4u) ||
        (dims.size() == 3u && dims[0] >= 4u && dims[1] >= 4u && (dims[2] == 1u || dims[2] == 3u || dims[2] == 4u))) {
        entry.snapshot.canViewAsImage = true;
        entry.snapshot.image.height = keel::as<keel::u32>(dims[0]);
        entry.snapshot.image.width = keel::as<keel::u32>(dims[1]);
        entry.snapshot.image.channels = dims.size() == 3u ? keel::as<keel::u32>(dims[2]) : 1u;
        entry.snapshot.image.pageCount = 1u;
        entry.snapshot.image.bitsPerSample = 32u;
        entry.snapshot.image.sampleFormat = ImageSampleFormat::Float32;
        entry.snapshot.image.formatLabel = keel::String::from("Matrix Image");
    }

    entry.tensorColMajor.reserve(colMajorValues.size());
    for (keel::usize i = 0u; i < colMajorValues.size(); ++i) {
        entry.tensorColMajor.push_back(colMajorValues[i]);
    }
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutTable(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::ArrayRef<InspectTableColumn> columns,
    keel::u64 rowCount,
    keel::ArrayRef<keel::String> rowMajorCells,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Table;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from("TABLE");
    entry.snapshot.subtitle = keel::format("{} rows x {} columns", rowCount, columns.size());
    entry.snapshot.canViewAsTensor = true;
    entry.snapshot.canViewAsContainer = !attributes.empty();
    entry.snapshot.tensor.dtype = InspectDType::Table;
    entry.snapshot.tensor.isTable = true;
    entry.snapshot.tensor.readOnly = true;
    entry.snapshot.tensor.dims.push_back(rowCount);
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(columns.size()));
    entry.snapshot.tensor.tableColumns.reserve(columns.size());
    for (keel::usize i = 0u; i < columns.size(); ++i) {
        entry.snapshot.tensor.tableColumns.push_back(columns[i].Clone());
    }
    entry.tableRowMajor.reserve(rowMajorCells.size());
    for (keel::usize i = 0u; i < rowMajorCells.size(); ++i) {
        entry.tableRowMajor.push_back(rowMajorCells[i].clone());
    }
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutSignalF32(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::f64 sampleRate,
    keel::u32 channels,
    keel::u64 totalFrames,
    keel::ArrayRef<keel::f32> planarSamples,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    const keel::f64 sr = sampleRate > 1.0 ? sampleRate : 48000.0;
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Signal;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.canViewAsSignal = true;
    entry.snapshot.canViewAsTensor = true;
    entry.snapshot.canViewAsContainer = !attributes.empty();

    auto& sig = entry.snapshot.signal;
    sig.sampleRate = sr;
    sig.totalFrames = totalFrames;
    sig.channels = channels;
    sig.bitsPerSample = 32u;
    sig.durationSec = keel::as<keel::f64>(totalFrames) / sr;
    sig.formatLabel = keel::String::from(formatBadge);
    sig.encodingLabel = keel::String::from("float32 PCM");
    for (keel::u32 ch = 0u; ch < channels; ++ch) {
        if (channels == 2u) {
            sig.channelNames.push_back(keel::String::from(ch == 0u ? "Ch 1 (L)" : "Ch 2 (R)"));
        } else {
            sig.channelNames.push_back(keel::format("Ch {}", ch + 1u));
        }
    }

    entry.signalPlanar.reserve(planarSamples.size());
    for (keel::usize i = 0u; i < planarSamples.size(); ++i) {
        entry.signalPlanar.push_back(planarSamples[i]);
    }

    sig.overviewCols = totalFrames > 0u ? (totalFrames < 1024u ? keel::as<keel::u32>(totalFrames) : 1024u) : 0u;
    BuildSignalOverview(entry.signalPlanar.as_ref(), channels, totalFrames, sig.overviewCols, sig.overviewBuckets);

    entry.snapshot.tensor.dtype = InspectDType::Float32;
    entry.snapshot.tensor.dims.push_back(totalFrames);
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(channels));
    entry.snapshot.tensor.readOnly = true;
    entry.snapshot.subtitle = keel::format(
        "{} ch, {} Hz, {} frames",
        channels,
        keel::as<keel::u64>(sr),
        totalFrames
    );

    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutImageU8(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::u32 width,
    keel::u32 height,
    keel::u32 channels,
    keel::u32 pageCount,
    keel::ArrayRef<keel::u8> allPagesPixels,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    const keel::u32 pages = pageCount > 0u ? pageCount : 1u;
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Image;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.canViewAsImage = true;
    entry.snapshot.canViewAsTensor = true;
    entry.snapshot.canViewAsContainer = !attributes.empty();

    auto& img = entry.snapshot.image;
    img.width = width;
    img.height = height;
    img.channels = channels;
    img.pageCount = pages;
    img.bitsPerSample = 8u;
    img.sampleFormat = ImageSampleFormat::UInt8;
    img.formatLabel = keel::String::from(formatBadge);
    img.colorSpaceLabel = keel::String::from(
        channels == 1u ? "Grayscale" : (channels == 3u ? "RGB" : "RGBA")
    );

    entry.snapshot.tensor.dtype = InspectDType::UInt8;
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(height));
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(width));
    if (channels > 1u) {
        entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(channels));
    }
    if (pages > 1u) {
        entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(pages));
    }
    entry.snapshot.tensor.readOnly = true;
    entry.snapshot.subtitle = keel::format(
        "{}x{}x{} uint8 ({} page{})",
        width,
        height,
        channels,
        pages,
        pages == 1u ? "" : "s"
    );

    entry.imagePagesU8.reserve(allPagesPixels.size());
    for (keel::usize i = 0u; i < allPagesPixels.size(); ++i) {
        entry.imagePagesU8.push_back(allPagesPixels[i]);
    }
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutDicomVolumeF32(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectImageMeta& meta,
    keel::ArrayRef<keel::f32> allSlicesHu,
    keel::ArrayRef<InspectAttribute> dicomTags
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Dicom;
    entry.snapshot.title = !meta.seriesDescription.empty()
        ? meta.seriesDescription.clone()
        : keel::String::from("DICOM Series");
    entry.snapshot.formatBadge = keel::String::from("DICOM");
    entry.snapshot.canViewAsDicom = true;
    entry.snapshot.canViewAsImage = true;
    entry.snapshot.canViewAsTensor = true;
    entry.snapshot.canViewAsContainer = true;
    entry.snapshot.image = meta.Clone();
    entry.snapshot.image.isDicom = true;
    entry.snapshot.image.sampleFormat = ImageSampleFormat::Float32;
    if (entry.snapshot.image.pageCount == 0u) {
        entry.snapshot.image.pageCount = 1u;
    }

    entry.snapshot.tensor.dtype = InspectDType::Float32;
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(meta.height));
    entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(meta.width));
    if (entry.snapshot.image.pageCount > 1u) {
        entry.snapshot.tensor.dims.push_back(keel::as<keel::u64>(entry.snapshot.image.pageCount));
    }
    entry.snapshot.tensor.readOnly = true;
    entry.snapshot.subtitle = keel::format(
        "{} {}x{} ({} slices)",
        meta.modality.empty() ? keel::StringRef("OT") : meta.modality.as_ref(),
        meta.width,
        meta.height,
        entry.snapshot.image.pageCount
    );

    entry.dicomSlicesHu.reserve(allSlicesHu.size());
    for (keel::usize i = 0u; i < allSlicesHu.size(); ++i) {
        entry.dicomSlicesHu.push_back(allSlicesHu[i]);
    }
    CloneAttributesInto(dicomTags, entry.snapshot.attributes);
    ++m_impl->generation;
}

keel::u64 InMemoryInspectSource::Generation() const noexcept {
    return m_impl ? m_impl->generation : 0u;
}

bool InMemoryInspectSource::QueryNode(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    InspectNodeSnapshot& outSnapshot,
    bool& outPending
) {
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        outSnapshot = InspectNodeSnapshot{};
        outSnapshot.ok = false;
        outSnapshot.errorMsg = keel::format("Node not found: {}", key.as_ref());
        return false;
    }
    outSnapshot = entry->snapshot.Clone();
    return true;
}

bool InMemoryInspectSource::QueryTensorTile(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile,
    bool& outPending
) {
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        return false;
    }
    const auto& meta = entry->snapshot.tensor;
    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(meta.dims.as_ref());

    const keel::u64 maxRows = meta.RowsForAxes(norm.rowDim);
    const keel::u64 maxCols = meta.ColsForAxes(norm.colDim);
    if (startRow >= maxRows || startCol >= maxCols) {
        outTile = InspectTensorTile{};
        return true;
    }
    const keel::u32 actualRows = keel::as<keel::u32>(
        (startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount
    );
    const keel::u32 actualCols = keel::as<keel::u32>(
        (startCol + colCount > maxCols) ? (maxCols - startCol) : colCount
    );

    outTile = InspectTensorTile{};
    outTile.startRow = startRow;
    outTile.startCol = startCol;
    outTile.rowCount = actualRows;
    outTile.colCount = actualCols;

    const keel::usize cellTotal = keel::as<keel::usize>(actualRows) * keel::as<keel::usize>(actualCols);
    if (entry->snapshot.kind == InspectNodeKind::Table) {
        outTile.hasStrings = true;
        outTile.stringValues.resize(cellTotal);
        const keel::usize tableCols = entry->snapshot.tensor.tableColumns.size();
        for (keel::u32 r = 0u; r < actualRows; ++r) {
            for (keel::u32 c = 0u; c < actualCols; ++c) {
                const keel::u64 rr = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                const keel::u64 cc = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                const keel::usize srcIdx = keel::as<keel::usize>(rr) * tableCols + keel::as<keel::usize>(cc);
                if (srcIdx < entry->tableRowMajor.size()) {
                    outTile.stringValues[keel::as<keel::usize>(r) * actualCols + c] =
                        entry->tableRowMajor[srcIdx].clone();
                }
            }
        }
        return true;
    }

    outTile.realValues.resize(cellTotal);
    for (keel::u32 r = 0u; r < actualRows; ++r) {
        for (keel::u32 c = 0u; c < actualCols; ++c) {
            keel::f64 val = 0.0;
            if (!entry->tensorColMajor.empty()) {
                const keel::usize idx = ComputeColMajorLinearIndex(
                    meta.dims.as_ref(),
                    norm,
                    startRow + r,
                    startCol + c
                );
                if (idx < entry->tensorColMajor.size()) {
                    val = entry->tensorColMajor[idx];
                }
            } else if (!entry->signalPlanar.empty()) {
                const keel::u64 frame = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                const keel::u64 ch = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                const keel::usize idx = keel::as<keel::usize>(ch) *
                    keel::as<keel::usize>(entry->snapshot.signal.totalFrames) +
                    keel::as<keel::usize>(frame);
                if (idx < entry->signalPlanar.size()) {
                    val = keel::as<keel::f64>(entry->signalPlanar[idx]);
                }
            } else if (!entry->dicomSlicesHu.empty()) {
                const keel::u64 rr = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                const keel::u64 cc = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                const keel::u64 sl = (norm.fixedIndices.size() >= 3u) ? norm.fixedIndices[2] : 0u;
                const keel::usize sliceArea = keel::as<keel::usize>(entry->snapshot.image.width) *
                    keel::as<keel::usize>(entry->snapshot.image.height);
                const keel::usize idx = keel::as<keel::usize>(sl) * sliceArea +
                    keel::as<keel::usize>(rr) * entry->snapshot.image.width + keel::as<keel::usize>(cc);
                if (idx < entry->dicomSlicesHu.size()) {
                    val = keel::as<keel::f64>(entry->dicomSlicesHu[idx]);
                }
            } else if (!entry->imagePagesU8.empty()) {
                const keel::u64 rr = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                const keel::u64 cc = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                const keel::u32 chs = entry->snapshot.image.channels;
                const keel::u64 ch = (chs > 1u && norm.fixedIndices.size() >= 3u) ? norm.fixedIndices[2] : 0u;
                const keel::u64 pg = (entry->snapshot.image.pageCount > 1u && norm.fixedIndices.size() >= 4u)
                    ? norm.fixedIndices[3]
                    : ((chs == 1u && norm.fixedIndices.size() >= 3u) ? norm.fixedIndices[2] : 0u);
                const keel::usize pageBytes = keel::as<keel::usize>(entry->snapshot.image.width) *
                    keel::as<keel::usize>(entry->snapshot.image.height) * chs;
                const keel::usize idx = keel::as<keel::usize>(pg) * pageBytes +
                    (keel::as<keel::usize>(rr) * entry->snapshot.image.width + keel::as<keel::usize>(cc)) * chs +
                    keel::as<keel::usize>(ch);
                if (idx < entry->imagePagesU8.size()) {
                    val = keel::as<keel::f64>(entry->imagePagesU8[idx]);
                }
            }
            outTile.realValues[keel::as<keel::usize>(r) * actualCols + c] = val;
        }
    }
    return true;
}

bool InMemoryInspectSource::QueryTensorStats(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSliceSpec& slice,
    InspectTensorStats& outStats,
    bool& outPending
) {
    outPending = false;
    outStats = InspectTensorStats{};
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry || entry->snapshot.kind == InspectNodeKind::Table) {
        return false;
    }

    const auto& meta = entry->snapshot.tensor;
    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(meta.dims.as_ref());
    const keel::u64 maxRows = meta.RowsForAxes(norm.rowDim);
    const keel::u64 maxCols = meta.ColsForAxes(norm.colDim);
    if (maxRows == 0u || maxCols == 0u) {
        return true;
    }

    // Cap scan at 262,144 elements so stats never stall huge slices.
    const keel::u64 rowLimit = maxRows > 1024u ? 1024u : maxRows;
    const keel::u64 colLimit = maxCols > 256u ? 256u : maxCols;
    InspectTensorTile tile{};
    bool dummyPending = false;
    if (!QueryTensorTile(
            rootUri,
            path,
            norm,
            0u,
            0u,
            keel::as<keel::u32>(rowLimit),
            keel::as<keel::u32>(colLimit),
            tile,
            dummyPending
        )) {
        return false;
    }

    keel::f64 lo = keel::kInf;
    keel::f64 hi = -keel::kInf;
    keel::f64 mean = 0.0;
    keel::f64 m2 = 0.0;
    keel::u64 finiteCnt = 0u;
    keel::u64 nanCnt = 0u;
    for (keel::usize i = 0u; i < tile.realValues.size(); ++i) {
        const keel::f64 x = tile.realValues[i];
        if (keel::is_nan(x)) {
            ++nanCnt;
            continue;
        }
        if (keel::is_inf(x)) {
            continue;
        }
        ++finiteCnt;
        if (x < lo) lo = x;
        if (x > hi) hi = x;
        const keel::f64 delta = x - mean;
        mean += delta / keel::as<keel::f64>(finiteCnt);
        m2 += delta * (x - mean);
    }

    outStats.valid = finiteCnt > 0u || nanCnt > 0u;
    outStats.finiteCount = finiteCnt;
    outStats.nanCount = nanCnt;
    if (finiteCnt > 0u) {
        outStats.minVal = lo;
        outStats.maxVal = hi;
        outStats.meanVal = mean;
        outStats.stdVal = finiteCnt > 1u ? keel::sqrt(m2 / keel::as<keel::f64>(finiteCnt - 1u)) : 0.0;
    }
    return true;
}

bool InMemoryInspectSource::QuerySignalWindow(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 startFrame,
    keel::u32 frameCount,
    InspectSignalWindow& outWindow,
    bool& outPending
) {
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        return false;
    }

    if (!entry->signalPlanar.empty()) {
        const keel::u64 totalFrames = entry->snapshot.signal.totalFrames;
        const keel::u32 chs = entry->snapshot.signal.channels;
        if (startFrame >= totalFrames || chs == 0u) {
            outWindow = InspectSignalWindow{};
            return true;
        }
        const keel::u32 count = keel::as<keel::u32>(
            (startFrame + frameCount > totalFrames) ? (totalFrames - startFrame) : frameCount
        );
        outWindow.startFrame = startFrame;
        outWindow.frameCount = count;
        outWindow.channels = chs;
        outWindow.planarSamples.resize(keel::as<keel::usize>(chs) * count);
        for (keel::u32 ch = 0u; ch < chs; ++ch) {
            const keel::usize srcBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(totalFrames) +
                keel::as<keel::usize>(startFrame);
            const keel::usize dstBase = keel::as<keel::usize>(ch) * count;
            for (keel::u32 f = 0u; f < count; ++f) {
                outWindow.planarSamples[dstBase + f] =
                    (srcBase + f < entry->signalPlanar.size()) ? entry->signalPlanar[srcBase + f] : 0.0f;
            }
        }
        return true;
    }

    if (!entry->tensorColMajor.empty() && entry->snapshot.canViewAsSignal) {
        const auto& dims = entry->snapshot.tensor.dims;
        const keel::u64 rows = dims.size() >= 1u ? dims[0] : 1u;
        const keel::u64 cols = dims.size() >= 2u ? dims[1] : 1u;
        const bool colFrames = rows >= cols;
        const keel::u64 totalFrames = colFrames ? rows : cols;
        const keel::u32 chs = keel::as<keel::u32>(colFrames ? cols : rows);
        if (startFrame >= totalFrames || chs == 0u) {
            outWindow = InspectSignalWindow{};
            return true;
        }
        const keel::u32 count = keel::as<keel::u32>(
            (startFrame + frameCount > totalFrames) ? (totalFrames - startFrame) : frameCount
        );
        outWindow.startFrame = startFrame;
        outWindow.frameCount = count;
        outWindow.channels = chs;
        outWindow.planarSamples.resize(keel::as<keel::usize>(chs) * count);
        for (keel::u32 ch = 0u; ch < chs; ++ch) {
            for (keel::u32 f = 0u; f < count; ++f) {
                const keel::u64 r = colFrames ? (startFrame + f) : ch;
                const keel::u64 c = colFrames ? ch : (startFrame + f);
                const keel::usize idx = keel::as<keel::usize>(c * rows + r);
                const keel::f32 sample = idx < entry->tensorColMajor.size()
                    ? keel::as<keel::f32>(entry->tensorColMajor[idx])
                    : 0.0f;
                outWindow.planarSamples[keel::as<keel::usize>(ch) * count + f] = sample;
            }
        }
        return true;
    }
    return false;
}

bool InMemoryInspectSource::QueryImagePlane(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u32 pageIndex,
    InspectImagePlane& outPlane,
    bool& outPending
) {
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        return false;
    }

    const auto& img = entry->snapshot.image;
    if (!entry->dicomSlicesHu.empty()) {
        const keel::u32 slice = pageIndex < img.pageCount ? pageIndex : 0u;
        const keel::usize sliceSamples = keel::as<keel::usize>(img.width) * keel::as<keel::usize>(img.height);
        const keel::usize offset = keel::as<keel::usize>(slice) * sliceSamples;
        outPlane = InspectImagePlane{};
        outPlane.pageIndex = slice;
        outPlane.width = img.width;
        outPlane.height = img.height;
        outPlane.channels = 1u;
        outPlane.sampleFormat = ImageSampleFormat::Float32;
        outPlane.generation = (m_impl->generation << 16u) ^ keel::as<keel::u64>(slice + 1u);
        outPlane.f32Pixels.resize(sliceSamples);
        keel::f32 lo = 1.0e30f;
        keel::f32 hi = -1.0e30f;
        for (keel::usize i = 0u; i < sliceSamples; ++i) {
            const keel::f32 v = (offset + i < entry->dicomSlicesHu.size()) ? entry->dicomSlicesHu[offset + i] : 0.0f;
            outPlane.f32Pixels[i] = v;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        outPlane.dataMin = sliceSamples > 0u ? lo : 0.0f;
        outPlane.dataMax = sliceSamples > 0u ? hi : 1.0f;
        return true;
    }

    if (!entry->imagePagesU8.empty()) {
        const keel::u32 pg = pageIndex < img.pageCount ? pageIndex : 0u;
        const keel::usize pageBytes = keel::as<keel::usize>(img.width) *
            keel::as<keel::usize>(img.height) * img.channels;
        const keel::usize offset = keel::as<keel::usize>(pg) * pageBytes;
        outPlane = InspectImagePlane{};
        outPlane.pageIndex = pg;
        outPlane.width = img.width;
        outPlane.height = img.height;
        outPlane.channels = img.channels;
        outPlane.sampleFormat = ImageSampleFormat::UInt8;
        outPlane.generation = (m_impl->generation << 16u) ^ keel::as<keel::u64>(pg + 1u);
        outPlane.u8Pixels.resize(pageBytes);
        for (keel::usize i = 0u; i < pageBytes; ++i) {
            outPlane.u8Pixels[i] = (offset + i < entry->imagePagesU8.size()) ? entry->imagePagesU8[offset + i] : 0u;
        }
        outPlane.dataMin = 0.0f;
        outPlane.dataMax = 255.0f;
        return true;
    }

    if (!entry->tensorColMajor.empty() && entry->snapshot.canViewAsImage) {
        const keel::u32 w = img.width;
        const keel::u32 h = img.height;
        const keel::u32 chs = img.channels;
        const keel::usize total = keel::as<keel::usize>(w) * h * chs;
        outPlane = InspectImagePlane{};
        outPlane.pageIndex = 0u;
        outPlane.width = w;
        outPlane.height = h;
        outPlane.channels = chs;
        outPlane.sampleFormat = ImageSampleFormat::Float32;
        outPlane.generation = (m_impl->generation << 16u) ^ 1u;
        outPlane.f32Pixels.resize(total);
        keel::f32 lo = 1.0e30f;
        keel::f32 hi = -1.0e30f;
        for (keel::u32 r = 0u; r < h; ++r) {
            for (keel::u32 c = 0u; c < w; ++c) {
                for (keel::u32 ch = 0u; ch < chs; ++ch) {
                    const keel::usize srcIdx = keel::as<keel::usize>(ch) * w * h +
                        keel::as<keel::usize>(c) * h + r;
                    const keel::f32 v = srcIdx < entry->tensorColMajor.size()
                        ? keel::as<keel::f32>(entry->tensorColMajor[srcIdx])
                        : 0.0f;
                    outPlane.f32Pixels[(keel::as<keel::usize>(r) * w + c) * chs + ch] = v;
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
            }
        }
        outPlane.dataMin = total > 0u ? lo : 0.0f;
        outPlane.dataMax = total > 0u ? hi : 1.0f;
        return true;
    }
    return false;
}

bool InMemoryInspectSource::CommitTensorCell(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSliceSpec& slice,
    keel::u64 row,
    keel::u64 col,
    keel::StringRef newValueText,
    keel::String& outError
) {
    const keel::String key = FormatInspectPathKey(rootUri, path);
    auto* entry = m_impl->FindMut(key.as_ref());
    if (!entry) {
        outError = keel::String::from("Node not found");
        return false;
    }
    if (entry->snapshot.tensor.readOnly || entry->tensorColMajor.empty()) {
        outError = keel::String::from("Target tensor is read-only");
        return false;
    }
    auto parsed = keel::parse_f64(newValueText.trim());
    if (!parsed) {
        outError = keel::String::from("Invalid numeric literal");
        return false;
    }
    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(entry->snapshot.tensor.dims.as_ref());
    const keel::usize idx = ComputeColMajorLinearIndex(
        entry->snapshot.tensor.dims.as_ref(),
        norm,
        row,
        col
    );
    if (idx >= entry->tensorColMajor.size()) {
        outError = keel::String::from("Cell index out of bounds");
        return false;
    }
    entry->tensorColMajor[idx] = parsed.value();
    ++m_impl->generation;
    return true;
}

} // namespace guikit::inspector
