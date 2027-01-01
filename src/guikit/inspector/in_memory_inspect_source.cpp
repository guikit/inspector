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

keel::usize CountLinesInUtf8(keel::StringRef s) noexcept {
    if (s.empty()) {
        return 0u;
    }
    keel::usize lines = 1u;
    for (keel::usize i = 0u; i < s.size(); ++i) {
        if (s[i] == '\n') {
            ++lines;
        }
    }
    return lines;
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

guikit::plot::SeriesDocument CloneSeriesDoc(const guikit::plot::SeriesDocument& src) {
    guikit::plot::SeriesDocument dst{};
    dst.nodeId = src.nodeId;
    dst.seriesIndex = src.seriesIndex;
    dst.kind = src.kind;
    dst.visible = src.visible;
    dst.handleVisible = src.handleVisible;
    dst.rightYAxis = src.rightYAxis;
    dst.is3D = src.is3D;
    dst.contourFilled = src.contourFilled;
    dst.contourAtZMin = src.contourAtZMin;
    dst.barStacked = src.barStacked;
    dst.barHorizontal = src.barHorizontal;
    dst.quiverAutoscale = src.quiverAutoscale;
    dst.fontBold = src.fontBold;
    dst.fontItalic = src.fontItalic;
    dst.textClip = src.textClip;
    dst.textBox = src.textBox;
    dst.halign = src.halign;
    dst.valign = src.valign;
    dst.cdataCols = src.cdataCols;
    dst.gridRows = src.gridRows;
    dst.gridCols = src.gridCols;
    dst.imageRows = src.imageRows;
    dst.imageCols = src.imageCols;
    dst.label = src.label.clone();
    dst.marker = src.marker.clone();
    dst.x = src.x.clone();
    dst.y = src.y.clone();
    dst.z = src.z.clone();
    dst.aux1 = src.aux1.clone();
    dst.aux2 = src.aux2.clone();
    dst.sizes = src.sizes.clone();
    dst.cdata = src.cdata.clone();
    dst.imagePixels = src.imagePixels.clone();
    dst.boxes.reserve(src.boxes.size());
    for (keel::usize i = 0u; i < src.boxes.size(); ++i) {
        guikit::plot::BoxSummaryDocument b{};
        b.xPos = src.boxes[i].xPos;
        b.boxWidth = src.boxes[i].boxWidth;
        b.q1 = src.boxes[i].q1;
        b.median = src.boxes[i].median;
        b.q3 = src.boxes[i].q3;
        b.whiskerLo = src.boxes[i].whiskerLo;
        b.whiskerHi = src.boxes[i].whiskerHi;
        b.outliers = src.boxes[i].outliers.clone();
        dst.boxes.push_back(keel::move(b));
    }
    dst.color = src.color;
    dst.faceColor = src.faceColor;
    dst.edgeColor = src.edgeColor;
    dst.markerFaceColor = src.markerFaceColor;
    dst.markerEdgeColor = src.markerEdgeColor;
    dst.faceMode = src.faceMode;
    dst.edgeMode = src.edgeMode;
    dst.markerFaceMode = src.markerFaceMode;
    dst.markerEdgeMode = src.markerEdgeMode;
    dst.lineStyle = src.lineStyle;
    dst.lineWidth = src.lineWidth;
    dst.markerSize = src.markerSize;
    dst.faceAlpha = src.faceAlpha;
    dst.barWidth = src.barWidth;
    dst.baseValue = src.baseValue;
    dst.quiverScale = src.quiverScale;
    dst.cMin = src.cMin;
    dst.cMax = src.cMax;
    dst.fontSize = src.fontSize;
    dst.textRotation = src.textRotation;
    dst.textMargin = src.textMargin;
    return dst;
}

guikit::plot::AxesDocument CloneAxesDoc(const guikit::plot::AxesDocument& src) {
    guikit::plot::AxesDocument dst{};
    dst.nodeId = src.nodeId;
    dst.isHeatmap = src.isHeatmap;
    dst.polar = src.polar;
    dst.is3D = src.is3D;
    dst.has3DContent = src.has3DContent;
    dst.visible = src.visible;
    dst.boxOn = src.boxOn;
    dst.xGrid = src.xGrid;
    dst.yGrid = src.yGrid;
    dst.zGrid = src.zGrid;
    dst.gridMinor = src.gridMinor;
    dst.xMinorGrid = src.xMinorGrid;
    dst.yMinorGrid = src.yMinorGrid;
    dst.zMinorGrid = src.zMinorGrid;
    dst.gridLineStyle = src.gridLineStyle;
    dst.minorGridLineStyle = src.minorGridLineStyle;
    dst.gridAlpha = src.gridAlpha;
    dst.aspectPreset = src.aspectPreset;
    dst.tightLimits = src.tightLimits;
    dst.titleVisible = src.titleVisible;
    dst.xLabelVisible = src.xLabelVisible;
    dst.yLabelVisible = src.yLabelVisible;
    dst.y2LabelVisible = src.y2LabelVisible;
    dst.zLabelVisible = src.zLabelVisible;
    dst.colormapReversed = src.colormapReversed;
    dst.climAuto = src.climAuto;
    dst.xLog = src.xLog;
    dst.yLog = src.yLog;
    dst.y2Log = src.y2Log;
    dst.zLog = src.zLog;
    dst.xReverse = src.xReverse;
    dst.yReverse = src.yReverse;
    dst.zReverse = src.zReverse;
    dst.yyEnabled = src.yyEnabled;
    dst.hasYLeftColor = src.hasYLeftColor;
    dst.hasYRightColor = src.hasYRightColor;
    dst.hasDataAspect = src.hasDataAspect;
    dst.hasPba = src.hasPba;
    dst.thetaClockwise = src.thetaClockwise;
    dst.colorbarVisible = src.colorbarVisible;
    dst.legendVisible = src.legendVisible;
    dst.legendBoxOn = src.legendBoxOn;
    dst.cellLabelVisible = src.cellLabelVisible;
    dst.linkX = src.linkX;
    dst.linkY = src.linkY;
    dst.linkGroupId = src.linkGroupId;
    dst.hasExplicitXLim = src.hasExplicitXLim;
    dst.hasExplicitYLim = src.hasExplicitYLim;
    dst.hasExplicitY2Lim = src.hasExplicitY2Lim;
    dst.hasExplicitZLim = src.hasExplicitZLim;
    dst.hasExplicitRLim = src.hasExplicitRLim;
    dst.hasExplicitCLim = src.hasExplicitCLim;
    dst.posLeft = src.posLeft;
    dst.posBottom = src.posBottom;
    dst.posWidth = src.posWidth;
    dst.posHeight = src.posHeight;
    dst.posIsOuterSlot = src.posIsOuterSlot;
    dst.xLo = src.xLo;
    dst.xHi = src.xHi;
    dst.yLo = src.yLo;
    dst.yHi = src.yHi;
    dst.y2Lo = src.y2Lo;
    dst.y2Hi = src.y2Hi;
    dst.zLo = src.zLo;
    dst.zHi = src.zHi;
    dst.rLo = src.rLo;
    dst.rHi = src.rHi;
    dst.cLo = src.cLo;
    dst.cHi = src.cHi;
    dst.darX = src.darX;
    dst.darY = src.darY;
    dst.darZ = src.darZ;
    dst.pbaX = src.pbaX;
    dst.pbaY = src.pbaY;
    dst.pbaZ = src.pbaZ;
    dst.viewAz = src.viewAz;
    dst.viewEl = src.viewEl;
    dst.rAxisDeg = src.rAxisDeg;
    dst.yLeftColor = src.yLeftColor;
    dst.yRightColor = src.yRightColor;
    dst.fontSize = src.fontSize;
    dst.lineWidth = src.lineWidth;
    dst.xTickRot = src.xTickRot;
    dst.yTickRot = src.yTickRot;
    dst.title = src.title.clone();
    dst.subtitle = src.subtitle.clone();
    dst.xLabel = src.xLabel.clone();
    dst.yLabel = src.yLabel.clone();
    dst.yLabel2 = src.yLabel2.clone();
    dst.zLabel = src.zLabel.clone();
    dst.colormapName = src.colormapName.clone();
    dst.customColormapLut = src.customColormapLut.clone();
    dst.colorbarLocation = src.colorbarLocation.clone();
    dst.colorbarLabel = src.colorbarLabel.clone();
    dst.legendLocation = src.legendLocation.clone();
    dst.thetaZeroLoc = src.thetaZeroLoc.clone();
    dst.xTicks = src.xTicks.clone();
    dst.yTicks = src.yTicks.clone();
    dst.zTicks = src.zTicks.clone();
    dst.rTicks = src.rTicks.clone();
    dst.thetaTicks = src.thetaTicks.clone();
    for (const auto& s : src.xTickLabels) dst.xTickLabels.push_back(s.clone());
    for (const auto& s : src.yTickLabels) dst.yTickLabels.push_back(s.clone());
    for (const auto& s : src.zTickLabels) dst.zTickLabels.push_back(s.clone());
    for (const auto& s : src.thetaTickLabels) dst.thetaTickLabels.push_back(s.clone());
    dst.series.reserve(src.series.size());
    for (keel::usize i = 0u; i < src.series.size(); ++i) {
        dst.series.push_back(CloneSeriesDoc(src.series[i]));
    }
    dst.CaptureBaselineIfNeeded();
    return dst;
}

} // namespace

guikit::plot::FigureDocument CloneFigureDocument(const guikit::plot::FigureDocument& src) {
    guikit::plot::FigureDocument dst{};
    dst.figNodeId = src.figNodeId;
    dst.figNumber = src.figNumber;
    dst.generation = src.generation;
    dst.currentAxesId = src.currentAxesId;
    dst.bgColor = src.bgColor;
    dst.name = src.name.clone();
    dst.displayTitle = src.displayTitle.clone();
    dst.superTitle = src.superTitle.clone();
    dst.superTitleFontSize = src.superTitleFontSize;
    dst.superTitleBold = src.superTitleBold;
    dst.superTitleVisible = src.superTitleVisible;
    dst.canvasTheme = src.canvasTheme;
    dst.seriesPalette = src.seriesPalette;
    dst.hasCustomSeriesPalette = src.hasCustomSeriesPalette;
    dst.axes.reserve(src.axes.size());
    for (keel::usize i = 0u; i < src.axes.size(); ++i) {
        dst.axes.push_back(CloneAxesDoc(src.axes[i]));
    }
    dst.annotations.reserve(src.annotations.size());
    for (keel::usize i = 0u; i < src.annotations.size(); ++i) {
        guikit::plot::AnnotationDocument a{};
        a.nodeId = src.annotations[i].nodeId;
        a.shapeType = src.annotations[i].shapeType.clone();
        a.x1 = src.annotations[i].x1;
        a.y1 = src.annotations[i].y1;
        a.x2 = src.annotations[i].x2;
        a.y2 = src.annotations[i].y2;
        a.text = src.annotations[i].text.clone();
        a.color = src.annotations[i].color;
        a.faceColor = src.annotations[i].faceColor;
        a.hasFaceColor = src.annotations[i].hasFaceColor;
        a.hasEdge = src.annotations[i].hasEdge;
        a.halign = src.annotations[i].halign;
        a.valign = src.annotations[i].valign;
        a.fontSize = src.annotations[i].fontSize;
        a.fontBold = src.annotations[i].fontBold;
        a.fontItalic = src.annotations[i].fontItalic;
        dst.annotations.push_back(keel::move(a));
    }
    dst.CaptureBaselineIfNeeded();
    return dst;
}

struct InMemoryInspectSource::Impl {
    struct NodeEntry {
        keel::String key{};
        InspectNodeSnapshot snapshot{};
        keel::Array<keel::f64> tensorColMajor{};
        keel::Array<keel::String> tableRowMajor{};
        keel::Array<keel::f32> signalPlanar{};
        keel::Array<keel::u8> imagePagesU8{};
        keel::Array<keel::f32> dicomSlicesHu{};
        keel::Array<guikit::plot::FigureDocument> figures{};
        keel::String textUtf8{};
        keel::Array<keel::u8> rawBytes{};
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
    entry.snapshot.viewMask = InspectViewMask::Container;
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
    entry.snapshot.viewMask = InspectViewMask::Tensor | InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

    const keel::u64 total = entry.snapshot.tensor.Numel();
    if (dims.size() <= 2u && total >= 32u) {
        const keel::u64 rows = dims.size() >= 1u ? dims[0] : 1u;
        const keel::u64 cols = dims.size() >= 2u ? dims[1] : 1u;
        const bool colFrames = rows >= cols;
        const keel::u64 frames = colFrames ? rows : cols;
        const keel::u32 chs = keel::as<keel::u32>(colFrames ? cols : rows);
        if (chs >= 1u && chs <= 16u && frames >= 32u) {
            entry.snapshot.viewMask |= InspectViewMask::Signal;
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
        entry.snapshot.viewMask |= InspectViewMask::Image;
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
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(entry.tensorColMajor.size() * sizeof(keel::f64));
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
    keel::ArrayRef<InspectAttribute> attributes,
    bool writable
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Table;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from("TABLE");
    entry.snapshot.subtitle = keel::format("{} rows x {} columns", rowCount, columns.size());
    entry.snapshot.viewMask = InspectViewMask::Tensor;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }
    entry.snapshot.tensor.dtype = InspectDType::Table;
    entry.snapshot.tensor.isTable = true;
    entry.snapshot.tensor.readOnly = !writable;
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
    entry.snapshot.viewMask = InspectViewMask::Signal | InspectViewMask::Tensor | InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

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
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(entry.signalPlanar.size() * sizeof(keel::f32));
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
    entry.snapshot.viewMask = InspectViewMask::Image | InspectViewMask::Tensor | InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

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
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(entry.imagePagesU8.size());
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
    entry.snapshot.viewMask =
        InspectViewMask::Dicom | InspectViewMask::Image |
        InspectViewMask::Tensor | InspectViewMask::Container | InspectViewMask::Hex;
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
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(entry.dicomSlicesHu.size() * sizeof(keel::f32));
    CloneAttributesInto(dicomTags, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutFigure(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    const guikit::plot::FigureDocument& figure,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    PutFigures(
        rootUri,
        path,
        title,
        keel::ArrayRef<guikit::plot::FigureDocument>(&figure, 1u),
        formatBadge,
        attributes
    );
}

void InMemoryInspectSource::PutFigures(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::ArrayRef<guikit::plot::FigureDocument> figures,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Figure;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.viewMask = InspectViewMask::Figure;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

    keel::u32 axesTotal = 0u;
    keel::u32 seriesTotal = 0u;
    bool any3d = false;
    entry.figures.reserve(figures.size());
    for (keel::usize i = 0u; i < figures.size(); ++i) {
        axesTotal += keel::as<keel::u32>(figures[i].axes.size());
        for (const auto& ax : figures[i].axes) {
            seriesTotal += keel::as<keel::u32>(ax.series.size());
            if (ax.is3D) any3d = true;
        }
        entry.figures.push_back(CloneFigureDocument(figures[i]));
    }
    entry.snapshot.figure.figureCount = keel::as<keel::u32>(figures.size());
    entry.snapshot.figure.axesCount = axesTotal;
    entry.snapshot.figure.seriesCount = seriesTotal;
    entry.snapshot.figure.has3D = any3d;
    entry.snapshot.figure.schemaLabel = keel::String::from("In-Memory Figure");
    entry.snapshot.subtitle = keel::format(
        "{} figure{}, {} subplot{}, {} series",
        figures.size(),
        figures.size() == 1u ? "" : "s",
        axesTotal,
        axesTotal == 1u ? "" : "s",
        seriesTotal
    );
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutText(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::StringRef utf8Text,
    bool writable,
    keel::StringRef languageHint,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Text;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.viewMask = InspectViewMask::Text | InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

    entry.textUtf8 = keel::String::from(utf8Text);
    const auto encInfo = keel::detect_text_encoding(
        keel::ByteRef(reinterpret_cast<const keel::u8*>(utf8Text.data()), utf8Text.size())
    );
    entry.snapshot.text.encoding = keel::TextEncoding::Utf8;
    entry.snapshot.text.eol = (encInfo.eol == keel::EolKind::Mixed) ? keel::EolKind::Lf : encInfo.eol;
    entry.snapshot.text.writable = writable;
    entry.snapshot.text.totalBytes = keel::as<keel::u64>(utf8Text.size());
    entry.snapshot.text.lineCount = CountLinesInUtf8(utf8Text);
    entry.snapshot.text.languageHint = keel::String::from(languageHint.empty() ? title : languageHint);
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(utf8Text.size());
    entry.snapshot.subtitle = keel::format(
        "{} lines, {}",
        entry.snapshot.text.lineCount,
        FormatHumanBytes(entry.snapshot.text.totalBytes).as_ref()
    );
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutMarkdown(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::StringRef utf8Markdown,
    bool writable,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Markdown;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from("MD");
    entry.snapshot.viewMask = InspectViewMask::Markdown | InspectViewMask::Text | InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

    entry.textUtf8 = keel::String::from(utf8Markdown);
    const auto encInfo = keel::detect_text_encoding(
        keel::ByteRef(reinterpret_cast<const keel::u8*>(utf8Markdown.data()), utf8Markdown.size())
    );
    entry.snapshot.text.encoding = keel::TextEncoding::Utf8;
    entry.snapshot.text.eol = (encInfo.eol == keel::EolKind::Mixed) ? keel::EolKind::Lf : encInfo.eol;
    entry.snapshot.text.writable = writable;
    entry.snapshot.text.totalBytes = keel::as<keel::u64>(utf8Markdown.size());
    entry.snapshot.text.lineCount = CountLinesInUtf8(utf8Markdown);
    entry.snapshot.text.languageHint = keel::String::from("markdown");
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(utf8Markdown.size());
    entry.snapshot.subtitle = keel::format(
        "{} lines, {}",
        entry.snapshot.text.lineCount,
        FormatHumanBytes(entry.snapshot.text.totalBytes).as_ref()
    );
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

void InMemoryInspectSource::PutBytes(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef title,
    keel::ByteRef rawBytes,
    keel::StringRef formatBadge,
    keel::ArrayRef<InspectAttribute> attributes
) {
    auto& entry = m_impl->Upsert(FormatInspectPathKey(rootUri, path));
    entry.snapshot.ok = true;
    entry.snapshot.kind = InspectNodeKind::Binary;
    entry.snapshot.title = keel::String::from(title);
    entry.snapshot.formatBadge = keel::String::from(formatBadge);
    entry.snapshot.viewMask = InspectViewMask::Hex;
    if (!attributes.empty()) {
        entry.snapshot.viewMask |= InspectViewMask::Container;
    }

    entry.rawBytes.resize(rawBytes.size());
    if (!rawBytes.empty()) {
        keel::mem_copy(entry.rawBytes.data(), rawBytes.data(), rawBytes.size());
    }
    entry.snapshot.binary.totalBytes = keel::as<keel::u64>(rawBytes.size());
    entry.snapshot.binary.mimeType = keel::String::from("application/octet-stream");
    entry.snapshot.subtitle = FormatHumanBytes(entry.snapshot.binary.totalBytes);
    CloneAttributesInto(attributes, entry.snapshot.attributes);
    ++m_impl->generation;
}

keel::String InMemoryInspectSource::GetStoredText(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path
) const {
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl ? m_impl->Find(key.as_ref()) : nullptr;
    return entry ? entry->textUtf8.clone() : keel::String{};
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
        if (!path.empty() && path.back().kind == InspectStepKind::Cell) {
            const keel::String parentKey = FormatInspectPathKey(rootUri, path.slice(0u, path.size() - 1u));
            const auto* parent = m_impl->Find(parentKey.as_ref());
            if (parent && parent->snapshot.kind == InspectNodeKind::Table) {
                const auto& cellStep = path.back();
                const keel::u64 r = !cellStep.coords.empty() ? cellStep.coords[0] : 0u;
                const keel::u64 c = cellStep.coords.size() >= 2u ? cellStep.coords[1] : 0u;
                const keel::usize cols = parent->snapshot.tensor.tableColumns.size();
                const keel::u64 rows = !parent->snapshot.tensor.dims.empty() ? parent->snapshot.tensor.dims[0] : 0u;
                const keel::usize flatIdx = keel::as<keel::usize>(r) * cols + keel::as<keel::usize>(c);
                if (r < rows && c < cols && flatIdx < parent->tableRowMajor.size()) {
                    const keel::StringRef val = parent->tableRowMajor[flatIdx].as_ref();
                    const keel::StringRef trimmed = val.trim_left();
                    keel::StringRef langHint = "";
                    if (trimmed.size() >= 2u && trimmed[0] == '<') {
                        langHint = "xml";
                    } else if (!trimmed.empty() && (trimmed[0] == '{' || trimmed[0] == '[')) {
                        langHint = "json";
                    }
                    outSnapshot = InspectNodeSnapshot{};
                    outSnapshot.ok = true;
                    outSnapshot.kind = InspectNodeKind::Text;
                    outSnapshot.title = !cellStep.name.empty()
                        ? cellStep.name.clone()
                        : keel::format("[{}, {}]", r + 1u, c + 1u);
                    outSnapshot.formatBadge = langHint == "xml"
                        ? keel::String::from("XML")
                        : (langHint == "json" ? keel::String::from("JSON") : keel::String::from("TEXT"));
                    outSnapshot.viewMask = InspectViewMask::Text | InspectViewMask::Hex;
                    outSnapshot.text.encoding = keel::TextEncoding::Utf8;
                    outSnapshot.text.eol = keel::EolKind::Lf;
                    outSnapshot.text.writable = !parent->snapshot.tensor.readOnly;
                    outSnapshot.text.totalBytes = keel::as<keel::u64>(val.size());
                    outSnapshot.text.lineCount = CountLinesInUtf8(val);
                    outSnapshot.text.languageHint = keel::String::from(langHint);
                    outSnapshot.binary.totalBytes = keel::as<keel::u64>(val.size());
                    outSnapshot.subtitle = keel::format(
                        "{} lines, {}",
                        outSnapshot.text.lineCount,
                        FormatHumanBytes(outSnapshot.text.totalBytes).as_ref()
                    );
                    return true;
                }
            }
        }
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

    if (!entry->tensorColMajor.empty() && entry->snapshot.CanViewAs(InspectViewMask::Signal)) {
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

    if (!entry->tensorColMajor.empty() && entry->snapshot.CanViewAs(InspectViewMask::Image)) {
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

bool InMemoryInspectSource::QueryFigureDocument(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::Array<guikit::plot::FigureDocument>& outFigures,
    bool& outPending
) {
    outPending = false;
    outFigures.clear();
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry || entry->figures.empty()) {
        return false;
    }
    outFigures.reserve(entry->figures.size());
    for (keel::usize i = 0u; i < entry->figures.size(); ++i) {
        outFigures.push_back(CloneFigureDocument(entry->figures[i]));
    }
    return true;
}

bool InMemoryInspectSource::QueryTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 windowOffset,
    keel::u32 maxBytes,
    InspectTextPayload& outText,
    bool& outPending
) {
    keel::discard(windowOffset);
    keel::discard(maxBytes);
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        if (!path.empty() && path.back().kind == InspectStepKind::Cell) {
            const keel::String parentKey = FormatInspectPathKey(rootUri, path.slice(0u, path.size() - 1u));
            const auto* parent = m_impl->Find(parentKey.as_ref());
            if (parent && parent->snapshot.kind == InspectNodeKind::Table) {
                const auto& cellStep = path.back();
                const keel::u64 r = !cellStep.coords.empty() ? cellStep.coords[0] : 0u;
                const keel::u64 c = cellStep.coords.size() >= 2u ? cellStep.coords[1] : 0u;
                const keel::usize cols = parent->snapshot.tensor.tableColumns.size();
                const keel::usize flatIdx = keel::as<keel::usize>(r) * cols + keel::as<keel::usize>(c);
                if (flatIdx < parent->tableRowMajor.size()) {
                    outText = InspectTextPayload{};
                    outText.utf8Text = parent->tableRowMajor[flatIdx].clone();
                    outText.encoding = keel::TextEncoding::Utf8;
                    outText.eol = keel::EolKind::Lf;
                    outText.writable = !parent->snapshot.tensor.readOnly;
                    outText.totalBytes = keel::as<keel::u64>(outText.utf8Text.size());
                    return true;
                }
            }
        }
        return false;
    }
    if (!entry->snapshot.CanViewAs(InspectViewMask::Text | InspectViewMask::Markdown)) {
        return false;
    }
    outText = InspectTextPayload{};
    outText.utf8Text = entry->textUtf8.clone();
    outText.encoding = entry->snapshot.text.encoding;
    outText.eol = entry->snapshot.text.eol;
    outText.hasBom = entry->snapshot.text.hasBom;
    outText.writable = entry->snapshot.text.writable;
    outText.isWindowed = false;
    outText.windowOffset = 0u;
    outText.totalBytes = keel::as<keel::u64>(entry->textUtf8.size());
    return true;
}

bool InMemoryInspectSource::CommitTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef utf8Text,
    keel::TextEncoding encoding,
    keel::EolKind eol,
    keel::String& outError
) {
    const keel::String key = FormatInspectPathKey(rootUri, path);
    auto* entry = m_impl->FindMut(key.as_ref());
    if (!entry) {
        if (!path.empty() && path.back().kind == InspectStepKind::Cell) {
            const keel::String parentKey = FormatInspectPathKey(rootUri, path.slice(0u, path.size() - 1u));
            auto* parent = m_impl->FindMut(parentKey.as_ref());
            if (parent && parent->snapshot.kind == InspectNodeKind::Table) {
                if (parent->snapshot.tensor.readOnly) {
                    outError = keel::String::from("Target table is read-only");
                    return false;
                }
                const auto& cellStep = path.back();
                const keel::u64 r = !cellStep.coords.empty() ? cellStep.coords[0] : 0u;
                const keel::u64 c = cellStep.coords.size() >= 2u ? cellStep.coords[1] : 0u;
                const keel::usize cols = parent->snapshot.tensor.tableColumns.size();
                const keel::usize flatIdx = keel::as<keel::usize>(r) * cols + keel::as<keel::usize>(c);
                if (flatIdx >= parent->tableRowMajor.size()) {
                    outError = keel::String::from("Cell index out of bounds");
                    return false;
                }
                parent->tableRowMajor[flatIdx] = keel::String::from(utf8Text);
                ++m_impl->generation;
                return true;
            }
        }
        outError = keel::String::from("Node not found");
        return false;
    }
    if (!entry->snapshot.text.writable) {
        outError = keel::String::from("Target text document is read-only");
        return false;
    }
    entry->textUtf8 = keel::String::from(utf8Text);
    entry->snapshot.text.encoding = encoding;
    entry->snapshot.text.eol = eol;
    entry->snapshot.text.totalBytes = keel::as<keel::u64>(utf8Text.size());
    entry->snapshot.text.lineCount = CountLinesInUtf8(utf8Text);
    entry->snapshot.binary.totalBytes = keel::as<keel::u64>(utf8Text.size());
    entry->snapshot.subtitle = keel::format(
        "{} lines, {}",
        entry->snapshot.text.lineCount,
        FormatHumanBytes(entry->snapshot.text.totalBytes).as_ref()
    );
    ++m_impl->generation;
    return true;
}

bool InMemoryInspectSource::QueryByteWindow(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 offset,
    keel::u32 length,
    InspectByteWindow& outWindow,
    bool& outPending
) {
    outPending = false;
    const keel::String key = FormatInspectPathKey(rootUri, path);
    const auto* entry = m_impl->Find(key.as_ref());
    if (!entry) {
        if (!path.empty() && path.back().kind == InspectStepKind::Cell) {
            const keel::String parentKey = FormatInspectPathKey(rootUri, path.slice(0u, path.size() - 1u));
            const auto* parent = m_impl->Find(parentKey.as_ref());
            if (parent && parent->snapshot.kind == InspectNodeKind::Table) {
                const auto& cellStep = path.back();
                const keel::u64 r = !cellStep.coords.empty() ? cellStep.coords[0] : 0u;
                const keel::u64 c = cellStep.coords.size() >= 2u ? cellStep.coords[1] : 0u;
                const keel::usize cols = parent->snapshot.tensor.tableColumns.size();
                const keel::usize flatIdx = keel::as<keel::usize>(r) * cols + keel::as<keel::usize>(c);
                if (flatIdx < parent->tableRowMajor.size()) {
                    const auto& str = parent->tableRowMajor[flatIdx];
                    outWindow = InspectByteWindow{};
                    outWindow.totalBytes = keel::as<keel::u64>(str.size());
                    outWindow.offset = offset;
                    if (offset >= outWindow.totalBytes || length == 0u) {
                        return true;
                    }
                    const keel::u64 avail = outWindow.totalBytes - offset;
                    const keel::usize take = keel::as<keel::usize>(avail < length ? avail : length);
                    outWindow.bytes.resize(take);
                    keel::mem_copy(
                        outWindow.bytes.data(),
                        reinterpret_cast<const keel::u8*>(str.data()) + keel::as<keel::usize>(offset),
                        take
                    );
                    return true;
                }
            }
        }
        return false;
    }

    keel::ByteRef view{};
    if (!entry->rawBytes.empty()) {
        view = entry->rawBytes.as_ref();
    } else if (!entry->textUtf8.empty()) {
        view = keel::ByteRef(
            reinterpret_cast<const keel::u8*>(entry->textUtf8.data()),
            entry->textUtf8.size()
        );
    } else if (!entry->imagePagesU8.empty()) {
        view = entry->imagePagesU8.as_ref();
    } else if (!entry->tensorColMajor.empty()) {
        view = keel::ByteRef(
            reinterpret_cast<const keel::u8*>(entry->tensorColMajor.data()),
            entry->tensorColMajor.size() * sizeof(keel::f64)
        );
    } else if (!entry->signalPlanar.empty()) {
        view = keel::ByteRef(
            reinterpret_cast<const keel::u8*>(entry->signalPlanar.data()),
            entry->signalPlanar.size() * sizeof(keel::f32)
        );
    } else if (!entry->dicomSlicesHu.empty()) {
        view = keel::ByteRef(
            reinterpret_cast<const keel::u8*>(entry->dicomSlicesHu.data()),
            entry->dicomSlicesHu.size() * sizeof(keel::f32)
        );
    }

    outWindow = InspectByteWindow{};
    outWindow.totalBytes = keel::as<keel::u64>(view.size());
    outWindow.offset = offset;
    if (offset >= outWindow.totalBytes || length == 0u) {
        return true;
    }
    const keel::u64 avail = outWindow.totalBytes - offset;
    const keel::usize take = keel::as<keel::usize>(avail < length ? avail : length);
    outWindow.bytes.resize(take);
    keel::mem_copy(outWindow.bytes.data(), view.data() + keel::as<keel::usize>(offset), take);
    return true;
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
