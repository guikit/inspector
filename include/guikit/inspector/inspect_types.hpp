#pragma once

#include "guikit/signal/signal_view.hpp"
#include "guikit/views/image_view.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/encoding.h"
#include "keel/filetype.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Semantic nature of an inspected node (orthogonal to container file format).
enum class InspectNodeKind : keel::u8 {
    Container = 0u, ///< Hierarchical group, archive, JSON/XML DOM, struct, cell, workbook, or metadata root
    Tensor    = 1u, ///< Scalar, vector, 2D matrix, or N-D numeric/string/char array
    Table     = 2u, ///< Named-column tabular dataset (CSV, TSV, XLS/XLSX worksheet, homogeneous JSON array)
    Signal    = 3u, ///< Single- or multi-channel sampled time-series / audio stream
    Image     = 4u, ///< 2D or multi-page raster/scientific image (PNG, JPEG, WebP, TIFF, BMP, GIF)
    Dicom     = 5u, ///< Medical / industrial DICOM image or 3D multi-frame series + tag dataset
    Figure    = 6u, ///< Scientific 2D/3D/Polar figure document (MATLAB `.fig` HG1/HG2 or live plot)
    Text      = 7u, ///< Source code, configuration, log, or plain-text document
    Markdown  = 8u, ///< Rich Markdown document (`.md` / `.markdown`) with Preview, Split, and Source modes
    Binary    = 9u  ///< Raw binary stream / executable / firmware / opaque payload viewed in HexInspector
};

/// Active visual representation override chosen by the user (`View As`).
enum class InspectViewMode : keel::u8 {
    Auto      = 0u, ///< Follow `InspectNodeSnapshot::kind`
    Nodes     = 1u, ///< Force hierarchical child nodes table
    Container = 1u, ///< Legacy alias for `Nodes`
    Tensor    = 2u, ///< Force virtualized numeric / string 2D grid
    Signal    = 3u, ///< Force Waveform + Spectrogram analyzer
    Image     = 4u, ///< Force 2D Image Viewer
    Dicom     = 5u, ///< Force DICOM Radiograph + Tags workstation
    Figure    = 6u, ///< Force interactive Scientific Figure canvas
    Text      = 7u, ///< Force syntax-highlighted Code / Text editor
    Markdown  = 8u, ///< Force Markdown Preview / Split / Source inspector
    Hex       = 9u, ///< Force virtualized Hex & Data Interpreter inspector
    Meta      = 10u ///< Force node attributes / metadata / tags table
};

/// Bitmask of representations supported by an `InspectNodeSnapshot`.
enum class InspectViewMask : keel::u32 {
    None      = 0u,
    Container = 1u << 0u,
    Tensor    = 1u << 1u,
    Signal    = 1u << 2u,
    Image     = 1u << 3u,
    Dicom     = 1u << 4u,
    Figure    = 1u << 5u,
    Text      = 1u << 6u,
    Markdown  = 1u << 7u,
    Hex       = 1u << 8u
};

[[nodiscard]] constexpr InspectViewMask operator|(InspectViewMask a, InspectViewMask b) noexcept {
    return static_cast<InspectViewMask>(keel::as<keel::u32>(a) | keel::as<keel::u32>(b));
}

[[nodiscard]] constexpr InspectViewMask operator&(InspectViewMask a, InspectViewMask b) noexcept {
    return static_cast<InspectViewMask>(keel::as<keel::u32>(a) & keel::as<keel::u32>(b));
}

[[nodiscard]] constexpr InspectViewMask operator~(InspectViewMask a) noexcept {
    return static_cast<InspectViewMask>(~keel::as<keel::u32>(a));
}

constexpr InspectViewMask& operator|=(InspectViewMask& a, InspectViewMask b) noexcept {
    a = a | b;
    return a;
}

constexpr InspectViewMask& operator&=(InspectViewMask& a, InspectViewMask b) noexcept {
    a = a & b;
    return a;
}

[[nodiscard]] constexpr bool HasInspectView(InspectViewMask mask, InspectViewMask flag) noexcept {
    return (keel::as<keel::u32>(mask) & keel::as<keel::u32>(flag)) != 0u;
}

[[nodiscard]] constexpr keel::u32 CountInspectViews(InspectViewMask mask) noexcept {
    keel::u32 v = keel::as<keel::u32>(mask);
    keel::u32 c = 0u;
    while (v != 0u) {
        v &= (v - 1u);
        ++c;
    }
    return c;
}

/// Editing policy applied to `TextInspector` and `MarkdownInspector` sessions.
enum class InspectorEditMode : keel::u8 {
    ReadOnly           = 0u, ///< Strictly read-only (`F3` quick view / archive entries / huge windowed files)
    ReadOnlyToggleable = 1u, ///< Opens read-only with a toolbar toggle to unlock editing when source is writable
    Editable           = 2u  ///< Opens directly in editable mode when source is writable (`F4` edit)
};

/// Element data type of a tensor or child node.
enum class InspectDType : keel::u8 {
    Float64 = 0u,
    Float32,
    Int8,
    UInt8,
    Int16,
    UInt16,
    Int32,
    UInt32,
    Int64,
    UInt64,
    Logical,
    Char,
    String,
    Complex64,
    Struct,
    Cell,
    Table,
    Object,
    Opaque
};

[[nodiscard]] keel::StringRef InspectDTypeName(InspectDType dt) noexcept;
[[nodiscard]] bool InspectDTypeIsNumeric(InspectDType dt) noexcept;

/// Numeric formatting mode in `TensorInspector`.
enum class InspectNumberFormat : keel::u8 {
    Compact = 0u,
    Fixed,
    Scientific
};

/// Kind of navigation step along an inspection path.
enum class InspectStepKind : keel::u8 {
    Child = 0u, ///< Named child group, archive entry, JSON key, XML element, dataset, variable, field, or sheet
    Index = 1u, ///< 0-based linear cell / element / array index
    Cell  = 2u  ///< Canonical 0-based N-D coordinate step into a string tensor/table cell
};

/// Single breadcrumb drill-in step inside a container or array.
struct InspectStep {
    InspectStepKind kind = InspectStepKind::Child;
    keel::String name{};
    keel::u64 index = 0u;
    keel::Array<keel::u64> coords{};

    [[nodiscard]] InspectStep Clone() const;
    [[nodiscard]] bool operator==(const InspectStep& other) const noexcept;
    [[nodiscard]] bool operator!=(const InspectStep& other) const noexcept { return !(*this == other); }
};

[[nodiscard]] keel::Array<InspectStep> CloneInspectPath(keel::ArrayRef<InspectStep> path);
[[nodiscard]] bool InspectPathsEqual(keel::ArrayRef<InspectStep> a, keel::ArrayRef<InspectStep> b) noexcept;
[[nodiscard]] keel::String FormatInspectPathKey(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path);
[[nodiscard]] keel::String FormatDimensionsText(keel::ArrayRef<keel::u64> dims);
[[nodiscard]] keel::String FormatHumanBytes(keel::u64 bytes);
[[nodiscard]] keel::String FormatInspectNumber(
    keel::f64 val,
    InspectNumberFormat mode = InspectNumberFormat::Compact,
    keel::i32 precision = 4
);

/// Key-value attribute, XML attribute, archive header, or DICOM tag `(gggg,eeee)` entry attached to a node.
struct InspectAttribute {
    keel::String key{};       ///< Attribute name or DICOM Keyword (e.g. "PatientName", "Units")
    keel::String tagText{};   ///< Optional tag code (e.g. "(0010,0010)")
    keel::String vrText{};    ///< Optional VR or storage class (e.g. "PN", "FLOAT64", "EXIF", "CRC32")
    keel::String valueText{}; ///< Formatted human-readable value

    [[nodiscard]] InspectAttribute Clone() const;
};

/// Child item listed inside a `Container` node.
struct InspectChildItem {
    keel::String name{};
    InspectStep step{};
    InspectNodeKind kind = InspectNodeKind::Tensor;
    InspectDType dtype = InspectDType::Float64;
    keel::String typeLabel{};
    keel::String dimsLabel{};
    keel::String preview{};
    keel::u64 byteSize = 0u;
    bool canDrill = true;
    bool hasStats = false;
    keel::f64 minVal = 0.0;
    keel::f64 maxVal = 0.0;
    keel::f64 meanVal = 0.0;

    [[nodiscard]] InspectChildItem Clone() const;
};

/// Column descriptor for `InspectNodeKind::Table`.
struct InspectTableColumn {
    keel::String name{};
    keel::String typeLabel{};
    keel::String unitLabel{};

    [[nodiscard]] InspectTableColumn Clone() const;
};

/// Metadata for a 2D/N-D tensor or tabular grid node.
struct InspectTensorMeta {
    InspectDType dtype = InspectDType::Float64;
    keel::Array<keel::u64> dims{};
    bool isComplex = false;
    bool readOnly = true;
    bool isTable = false;
    bool hasRowNames = false;
    keel::Array<InspectTableColumn> tableColumns{};

    [[nodiscard]] keel::u64 Numel() const noexcept;
    [[nodiscard]] keel::u64 RowsForAxes(keel::u32 rowDim) const noexcept;
    [[nodiscard]] keel::u64 ColsForAxes(keel::u32 colDim) const noexcept;
    [[nodiscard]] InspectTensorMeta Clone() const;
};

/// 2D slice selector into an N-D tensor (`rowDim`, `colDim`, and fixed 0-based indices for remaining axes).
struct InspectSliceSpec {
    keel::u32 rowDim = 0u;
    keel::u32 colDim = 1u;
    keel::Array<keel::u64> fixedIndices{};

    void NormalizeForDims(keel::ArrayRef<keel::u64> dims);
    [[nodiscard]] keel::u64 HashKey() const noexcept;
    [[nodiscard]] InspectSliceSpec Clone() const;
};

/// Rectangular 2D tile of tensor or table values.
struct InspectTensorTile {
    keel::u64 startRow = 0u;
    keel::u64 startCol = 0u;
    keel::u32 rowCount = 0u;
    keel::u32 colCount = 0u;
    bool isComplex = false;
    bool hasStrings = false;
    keel::Array<keel::f64> realValues{};      ///< Row-major `[r * colCount + c]`
    keel::Array<keel::f64> imagValues{};      ///< Row-major `[r * colCount + c]` when `isComplex`
    keel::Array<keel::String> stringValues{}; ///< Row-major `[r * colCount + c]` when `hasStrings`
    keel::Array<keel::String> rowNames{};     ///< Optional custom row labels `[0..rowCount)`
};

/// Summary statistics over the active 2D slice of a numeric tensor.
struct InspectTensorStats {
    bool valid = false;
    keel::u64 finiteCount = 0u;
    keel::u64 nanCount = 0u;
    keel::f64 minVal = 0.0;
    keel::f64 maxVal = 0.0;
    keel::f64 meanVal = 0.0;
    keel::f64 stdVal = 0.0;
};

/// Metadata and full-file peak/RMS overview envelope for an audio or sampled signal node.
struct InspectSignalMeta {
    keel::f64 sampleRate = 48000.0;
    keel::u64 totalFrames = 0u;
    keel::u32 channels = 1u;
    keel::u32 bitsPerSample = 16u;
    keel::f64 durationSec = 0.0;
    keel::String formatLabel{};
    keel::String encodingLabel{};
    keel::Array<keel::String> channelNames{};
    keel::u32 overviewCols = 0u;
    keel::Array<SignalOverviewBucket> overviewBuckets{}; ///< Planar `[ch * overviewCols + bucket]`

    [[nodiscard]] InspectSignalMeta Clone() const;
};

/// Decoded planar `f32` sample window `[ch * frameCount + frame]` for `SignalInspector`.
struct InspectSignalWindow {
    keel::u64 startFrame = 0u;
    keel::u32 frameCount = 0u;
    keel::u32 channels = 0u;
    keel::Array<keel::f32> planarSamples{};
};

/// Clinical / scientific Window-Level preset entry (e.g. CT Brain, Lung, Bone, DICOM header window).
struct InspectWindowPreset {
    keel::String label{};
    keel::f32 windowWidth = 400.0f;
    keel::f32 windowCenter = 40.0f;

    [[nodiscard]] InspectWindowPreset Clone() const;
};

/// Metadata for a 2D/multi-page raster image or 3D DICOM series.
struct InspectImageMeta {
    keel::u32 width = 0u;
    keel::u32 height = 0u;
    keel::u32 channels = 1u;
    keel::u32 pageCount = 1u;
    keel::u16 bitsPerSample = 8u;
    ImageSampleFormat sampleFormat = ImageSampleFormat::UInt8;
    keel::String formatLabel{};
    keel::String colorSpaceLabel{};
    keel::String unitLabel{}; ///< e.g. "HU" for calibrated CT DICOM

    bool isDicom = false;
    keel::String modality{};
    keel::String patientName{};
    keel::String patientId{};
    keel::String studyDescription{};
    keel::String seriesDescription{};
    keel::String transferSyntaxLabel{};
    keel::f64 pixelSpacingRowMm = 0.0;
    keel::f64 pixelSpacingColMm = 0.0;
    keel::f64 sliceThicknessMm = 0.0;
    bool hasRescale = false;
    keel::f64 rescaleSlope = 1.0;
    keel::f64 rescaleIntercept = 0.0;
    bool hasDefaultWindow = false;
    keel::f32 defaultWindowWidth = 400.0f;
    keel::f32 defaultWindowCenter = 40.0f;
    keel::Array<InspectWindowPreset> presets{};

    [[nodiscard]] InspectImageMeta Clone() const;
};

/// Decoded 2D image page or calibrated DICOM slice ready for `guikit::ImageView`.
struct InspectImagePlane {
    keel::u32 pageIndex = 0u;
    keel::u32 width = 0u;
    keel::u32 height = 0u;
    keel::u32 channels = 1u;
    ImageSampleFormat sampleFormat = ImageSampleFormat::UInt8;
    keel::u64 generation = 1u;
    keel::f32 dataMin = 0.0f;
    keel::f32 dataMax = 255.0f;
    keel::Array<keel::u8> u8Pixels{};
    keel::Array<keel::u16> u16Pixels{};
    keel::Array<keel::f32> f32Pixels{};

    [[nodiscard]] ImageViewData AsImageViewData() const noexcept;
};

/// Metadata for a scientific MATLAB `.fig` or in-memory figure collection node.
struct InspectFigureMeta {
    keel::u32 figureCount = 1u;
    keel::u32 axesCount = 0u;
    keel::u32 seriesCount = 0u;
    bool has3D = false;
    keel::String schemaLabel{};

    [[nodiscard]] InspectFigureMeta Clone() const;
};

/// Metadata for a text, source-code, or Markdown document node.
struct InspectTextMeta {
    keel::TextEncoding encoding = keel::TextEncoding::Utf8;
    keel::EolKind eol = keel::EolKind::Lf;
    bool hasBom = false;
    bool writable = false;
    bool isWindowed = false; ///< True for huge (>32 MiB) read-only files
    keel::u64 totalBytes = 0u;
    keel::u64 lineCount = 0u;
    keel::String languageHint{};

    [[nodiscard]] InspectTextMeta Clone() const;
};

/// Decoded UTF-8 payload (full document or read-only window) returned by `IInspectSource::QueryTextData`.
struct InspectTextPayload {
    keel::String utf8Text{};
    keel::TextEncoding encoding = keel::TextEncoding::Utf8;
    keel::EolKind eol = keel::EolKind::Lf;
    bool hasBom = false;
    bool writable = false;
    bool isWindowed = false;
    keel::u64 windowOffset = 0u;
    keel::u64 totalBytes = 0u;
};

/// Metadata for a raw binary / hex-viewable stream.
struct InspectBinaryMeta {
    keel::u64 totalBytes = 0u;
    keel::String mimeType{};

    [[nodiscard]] InspectBinaryMeta Clone() const;
};

/// Virtualized byte slice `[offset .. offset + bytes.size())` returned by `IInspectSource::QueryByteWindow`.
struct InspectByteWindow {
    keel::u64 offset = 0u;
    keel::u64 totalBytes = 0u;
    keel::Array<keel::u8> bytes{};
};

/// Full structural snapshot of one inspected node (root file, archive entry, memory root, or drilled child).
struct InspectNodeSnapshot {
    bool ok = false;
    keel::String errorMsg{};
    InspectNodeKind kind = InspectNodeKind::Container;
    keel::String title{};
    keel::String subtitle{};
    keel::String formatBadge{};

    InspectViewMask viewMask = InspectViewMask::None;

    keel::Array<InspectChildItem> children{};
    keel::Array<InspectAttribute> attributes{};
    InspectTensorMeta tensor{};
    InspectSignalMeta signal{};
    InspectImageMeta image{};
    InspectFigureMeta figure{};
    InspectTextMeta text{};
    InspectBinaryMeta binary{};

    [[nodiscard]] constexpr bool CanViewAs(InspectViewMask flag) const noexcept {
        return HasInspectView(viewMask, flag);
    }

    [[nodiscard]] InspectNodeSnapshot Clone() const;
};

/// Optional action button injected by an embedding host (e.g. "Load to Workspace" in NumKit IDE).
struct InspectHostAction {
    keel::String id{};
    keel::String label{};
    keel::String tooltip{};
    bool primary = false;
};

/// Context passed back to `onHostAction` when a host action button is clicked.
struct InspectActionContext {
    keel::StringRef actionId{};
    keel::StringRef rootUri{};
    keel::ArrayRef<InspectStep> path{};
    InspectNodeKind nodeKind = InspectNodeKind::Container;
    bool hasSignalSelection = false;
    keel::f64 selectionStartSec = 0.0;
    keel::f64 selectionEndSec = 0.0;
    keel::u32 activePageOrSlice = 0u;
    keel::u64 activeByteOffset = 0u;
};

} // namespace guikit::inspector
