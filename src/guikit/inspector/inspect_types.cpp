#include "guikit/inspector/inspect_types.hpp"

#include "keel/format.h"
#include "keel/hash.h"
#include "keel/math.h"
#include "keel/number.h"

namespace guikit::inspector {

keel::StringRef InspectDTypeName(InspectDType dt) noexcept {
    switch (dt) {
        case InspectDType::Float64:   return "float64";
        case InspectDType::Float32:   return "float32";
        case InspectDType::Int8:      return "int8";
        case InspectDType::UInt8:     return "uint8";
        case InspectDType::Int16:     return "int16";
        case InspectDType::UInt16:    return "uint16";
        case InspectDType::Int32:     return "int32";
        case InspectDType::UInt32:    return "uint32";
        case InspectDType::Int64:     return "int64";
        case InspectDType::UInt64:    return "uint64";
        case InspectDType::Logical:   return "logical";
        case InspectDType::Char:      return "char";
        case InspectDType::String:    return "string";
        case InspectDType::Complex64: return "complex";
        case InspectDType::Struct:    return "struct";
        case InspectDType::Cell:      return "cell";
        case InspectDType::Table:     return "table";
        case InspectDType::Object:    return "object";
        case InspectDType::Opaque:    return "opaque";
    }
    return "unknown";
}

bool InspectDTypeIsNumeric(InspectDType dt) noexcept {
    switch (dt) {
        case InspectDType::Float64:
        case InspectDType::Float32:
        case InspectDType::Int8:
        case InspectDType::UInt8:
        case InspectDType::Int16:
        case InspectDType::UInt16:
        case InspectDType::Int32:
        case InspectDType::UInt32:
        case InspectDType::Int64:
        case InspectDType::UInt64:
        case InspectDType::Logical:
        case InspectDType::Complex64:
            return true;
        default:
            return false;
    }
}

InspectStep InspectStep::Clone() const {
    InspectStep out{};
    out.kind = kind;
    out.name = name.clone();
    out.index = index;
    out.coords = coords.clone();
    return out;
}

bool InspectStep::operator==(const InspectStep& other) const noexcept {
    if (kind != other.kind) {
        return false;
    }
    if (kind == InspectStepKind::Index) {
        return index == other.index;
    }
    if (kind == InspectStepKind::Cell) {
        if (coords.size() != other.coords.size()) {
            return false;
        }
        for (keel::usize i = 0u; i < coords.size(); ++i) {
            if (coords[i] != other.coords[i]) {
                return false;
            }
        }
        return true;
    }
    return name == other.name;
}

keel::Array<InspectStep> CloneInspectPath(keel::ArrayRef<InspectStep> path) {
    keel::Array<InspectStep> out{};
    out.reserve(path.size());
    for (keel::usize i = 0u; i < path.size(); ++i) {
        out.push_back(path[i].Clone());
    }
    return out;
}

bool InspectPathsEqual(keel::ArrayRef<InspectStep> a, keel::ArrayRef<InspectStep> b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (keel::usize i = 0u; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            return false;
        }
    }
    return true;
}

keel::String FormatInspectPathKey(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    keel::String key = keel::String::from(rootUri);
    key.push_back('|');
    for (keel::usize i = 0u; i < path.size(); ++i) {
        if (i > 0u) {
            key.push_back('/');
        }
        if (path[i].kind == InspectStepKind::Child) {
            key.append(path[i].name.as_ref());
        } else if (path[i].kind == InspectStepKind::Cell) {
            key.append("@[");
            char buf[32]{};
            for (keel::usize d = 0u; d < path[i].coords.size(); ++d) {
                if (d > 0u) {
                    key.push_back(',');
                }
                key.append(keel::format_u64_to(path[i].coords[d], buf));
            }
            key.push_back(']');
        } else {
            char buf[32]{};
            const keel::StringRef num = keel::format_u64_to(path[i].index, buf);
            key.push_back('[');
            key.append(num);
            key.push_back(']');
        }
    }
    return key;
}

keel::String FormatDimensionsText(keel::ArrayRef<keel::u64> dims) {
    if (dims.empty()) {
        return keel::String::from("0");
    }
    keel::String out{};
    char buf[32]{};
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        if (i > 0u) {
            out.push_back('x');
        }
        out.append(keel::format_u64_to(dims[i], buf));
    }
    return out;
}

keel::String FormatHumanBytes(keel::u64 bytes) {
    if (bytes < 1024u) {
        return keel::format("{} B", bytes);
    }
    if (bytes < 1024ULL * 1024ULL) {
        return keel::format("{:.1f} KiB", keel::as<keel::f64>(bytes) / 1024.0);
    }
    if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        return keel::format("{:.2f} MiB", keel::as<keel::f64>(bytes) / (1024.0 * 1024.0));
    }
    return keel::format("{:.2f} GiB", keel::as<keel::f64>(bytes) / (1024.0 * 1024.0 * 1024.0));
}

keel::String FormatInspectNumber(
    keel::f64 val,
    InspectNumberFormat mode,
    keel::i32 precision
) {
    if (keel::is_nan(val)) {
        return keel::String::from("NaN");
    }
    if (keel::is_inf(val)) {
        return val < 0.0 ? keel::String::from("-Inf") : keel::String::from("Inf");
    }
    if (val == 0.0) {
        val = 0.0;
    }
    const keel::i32 prec = precision < 1 ? 1 : (precision > 14 ? 14 : precision);
    char buf[96]{};
    keel::usize len = 0u;
    switch (mode) {
        case InspectNumberFormat::Fixed:
            len = keel::format_f64_fixed(val, prec, buf, sizeof(buf));
            break;
        case InspectNumberFormat::Scientific:
            len = keel::format_f64_scientific(val, prec, false, buf, sizeof(buf));
            break;
        case InspectNumberFormat::Compact:
        default: {
            const keel::i32 sigDigits = prec < 3 ? 3 : (prec + 2);
            len = keel::format_f64_general(val, sigDigits, false, buf, sizeof(buf));
            break;
        }
    }
    return keel::String::from(keel::StringRef(buf, len));
}

InspectAttribute InspectAttribute::Clone() const {
    InspectAttribute out{};
    out.key = key.clone();
    out.tagText = tagText.clone();
    out.vrText = vrText.clone();
    out.valueText = valueText.clone();
    return out;
}

InspectChildItem InspectChildItem::Clone() const {
    InspectChildItem out{};
    out.name = name.clone();
    out.step = step.Clone();
    out.kind = kind;
    out.dtype = dtype;
    out.typeLabel = typeLabel.clone();
    out.dimsLabel = dimsLabel.clone();
    out.preview = preview.clone();
    out.byteSize = byteSize;
    out.canDrill = canDrill;
    out.hasStats = hasStats;
    out.minVal = minVal;
    out.maxVal = maxVal;
    out.meanVal = meanVal;
    return out;
}

InspectTableColumn InspectTableColumn::Clone() const {
    InspectTableColumn out{};
    out.name = name.clone();
    out.typeLabel = typeLabel.clone();
    out.unitLabel = unitLabel.clone();
    return out;
}

keel::u64 InspectTensorMeta::Numel() const noexcept {
    if (dims.empty()) {
        return 0u;
    }
    keel::u64 prod = 1u;
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        prod *= dims[i];
    }
    return prod;
}

keel::u64 InspectTensorMeta::RowsForAxes(keel::u32 rowDim) const noexcept {
    if (dims.empty()) {
        return 0u;
    }
    if (keel::as<keel::usize>(rowDim) < dims.size()) {
        return dims[keel::as<keel::usize>(rowDim)];
    }
    return 1u;
}

keel::u64 InspectTensorMeta::ColsForAxes(keel::u32 colDim) const noexcept {
    if (dims.empty()) {
        return 0u;
    }
    if (dims.size() == 1u) {
        return colDim == 0u ? dims[0] : 1u;
    }
    if (keel::as<keel::usize>(colDim) < dims.size()) {
        return dims[keel::as<keel::usize>(colDim)];
    }
    return 1u;
}

InspectTensorMeta InspectTensorMeta::Clone() const {
    InspectTensorMeta out{};
    out.dtype = dtype;
    out.dims = dims.clone();
    out.isComplex = isComplex;
    out.readOnly = readOnly;
    out.isTable = isTable;
    out.hasRowNames = hasRowNames;
    out.tableColumns.reserve(tableColumns.size());
    for (keel::usize i = 0u; i < tableColumns.size(); ++i) {
        out.tableColumns.push_back(tableColumns[i].Clone());
    }
    return out;
}

void InspectSliceSpec::NormalizeForDims(keel::ArrayRef<keel::u64> dims) {
    const keel::u32 rank = keel::as<keel::u32>(dims.size() < 2u ? 2u : dims.size());
    if (rowDim >= rank) {
        rowDim = 0u;
    }
    if (colDim >= rank || colDim == rowDim) {
        colDim = (rowDim == 0u) ? 1u : 0u;
    }
    if (fixedIndices.size() != dims.size()) {
        keel::Array<keel::u64> next{};
        next.resize(dims.size());
        for (keel::usize i = 0u; i < dims.size(); ++i) {
            next[i] = (i < fixedIndices.size()) ? fixedIndices[i] : 0u;
        }
        fixedIndices = keel::move(next);
    }
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        if (dims[i] == 0u) {
            fixedIndices[i] = 0u;
        } else if (fixedIndices[i] >= dims[i]) {
            fixedIndices[i] = dims[i] - 1u;
        }
    }
}

keel::u64 InspectSliceSpec::HashKey() const noexcept {
    keel::u64 h = keel::fnv1a64_int(rowDim);
    h = keel::fnv1a64_int(colDim, h);
    for (keel::usize i = 0u; i < fixedIndices.size(); ++i) {
        if (i != keel::as<keel::usize>(rowDim) && i != keel::as<keel::usize>(colDim)) {
            h = keel::fnv1a64_int(fixedIndices[i], h);
        } else {
            h = keel::fnv1a64_int(keel::u64{0u}, h);
        }
    }
    return h;
}

InspectSliceSpec InspectSliceSpec::Clone() const {
    InspectSliceSpec out{};
    out.rowDim = rowDim;
    out.colDim = colDim;
    out.fixedIndices = fixedIndices.clone();
    return out;
}

InspectSignalMeta InspectSignalMeta::Clone() const {
    InspectSignalMeta out{};
    out.sampleRate = sampleRate;
    out.totalFrames = totalFrames;
    out.channels = channels;
    out.bitsPerSample = bitsPerSample;
    out.durationSec = durationSec;
    out.formatLabel = formatLabel.clone();
    out.encodingLabel = encodingLabel.clone();
    out.channelNames.reserve(channelNames.size());
    for (keel::usize i = 0u; i < channelNames.size(); ++i) {
        out.channelNames.push_back(channelNames[i].clone());
    }
    out.overviewCols = overviewCols;
    out.overviewBuckets = overviewBuckets.clone();
    return out;
}

InspectWindowPreset InspectWindowPreset::Clone() const {
    InspectWindowPreset out{};
    out.label = label.clone();
    out.windowWidth = windowWidth;
    out.windowCenter = windowCenter;
    return out;
}

InspectImageMeta InspectImageMeta::Clone() const {
    InspectImageMeta out{};
    out.width = width;
    out.height = height;
    out.channels = channels;
    out.pageCount = pageCount;
    out.bitsPerSample = bitsPerSample;
    out.sampleFormat = sampleFormat;
    out.formatLabel = formatLabel.clone();
    out.colorSpaceLabel = colorSpaceLabel.clone();
    out.unitLabel = unitLabel.clone();
    out.isDicom = isDicom;
    out.modality = modality.clone();
    out.patientName = patientName.clone();
    out.patientId = patientId.clone();
    out.studyDescription = studyDescription.clone();
    out.seriesDescription = seriesDescription.clone();
    out.transferSyntaxLabel = transferSyntaxLabel.clone();
    out.pixelSpacingRowMm = pixelSpacingRowMm;
    out.pixelSpacingColMm = pixelSpacingColMm;
    out.sliceThicknessMm = sliceThicknessMm;
    out.hasRescale = hasRescale;
    out.rescaleSlope = rescaleSlope;
    out.rescaleIntercept = rescaleIntercept;
    out.hasDefaultWindow = hasDefaultWindow;
    out.defaultWindowWidth = defaultWindowWidth;
    out.defaultWindowCenter = defaultWindowCenter;
    out.presets.reserve(presets.size());
    for (keel::usize i = 0u; i < presets.size(); ++i) {
        out.presets.push_back(presets[i].Clone());
    }
    return out;
}

ImageViewData InspectImagePlane::AsImageViewData() const noexcept {
    if (width == 0u || height == 0u || channels == 0u) {
        return {};
    }
    switch (sampleFormat) {
        case ImageSampleFormat::Float32:
            return ImageViewData::FromFloat(f32Pixels.as_ref(), width, height, channels, generation);
        case ImageSampleFormat::UInt16:
            return ImageViewData::FromU16(u16Pixels.as_ref(), width, height, channels, generation);
        case ImageSampleFormat::UInt8:
        default:
            return ImageViewData::FromU8(u8Pixels.as_ref(), width, height, channels, generation);
    }
}

InspectFigureMeta InspectFigureMeta::Clone() const {
    InspectFigureMeta out{};
    out.figureCount = figureCount;
    out.axesCount = axesCount;
    out.seriesCount = seriesCount;
    out.has3D = has3D;
    out.schemaLabel = schemaLabel.clone();
    return out;
}

InspectTextMeta InspectTextMeta::Clone() const {
    InspectTextMeta out{};
    out.encoding = encoding;
    out.eol = eol;
    out.hasBom = hasBom;
    out.writable = writable;
    out.isWindowed = isWindowed;
    out.totalBytes = totalBytes;
    out.lineCount = lineCount;
    out.languageHint = languageHint.clone();
    return out;
}

InspectBinaryMeta InspectBinaryMeta::Clone() const {
    InspectBinaryMeta out{};
    out.totalBytes = totalBytes;
    out.mimeType = mimeType.clone();
    return out;
}

InspectNodeSnapshot InspectNodeSnapshot::Clone() const {
    InspectNodeSnapshot out{};
    out.ok = ok;
    out.errorMsg = errorMsg.clone();
    out.kind = kind;
    out.title = title.clone();
    out.subtitle = subtitle.clone();
    out.formatBadge = formatBadge.clone();
    out.viewMask = viewMask;
    out.children.reserve(children.size());
    for (keel::usize i = 0u; i < children.size(); ++i) {
        out.children.push_back(children[i].Clone());
    }
    out.attributes.reserve(attributes.size());
    for (keel::usize i = 0u; i < attributes.size(); ++i) {
        out.attributes.push_back(attributes[i].Clone());
    }
    out.tensor = tensor.Clone();
    out.signal = signal.Clone();
    out.image = image.Clone();
    out.figure = figure.Clone();
    out.text = text.Clone();
    out.binary = binary.Clone();
    return out;
}

} // namespace guikit::inspector
