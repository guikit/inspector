#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)

namespace {

InspectDType MapMatClass(keel::matfile::MatClass cls, bool isComplex) noexcept {
    if (isComplex && keel::matfile::class_is_numeric(cls)) {
        return InspectDType::Complex64;
    }
    using MC = keel::matfile::MatClass;
    switch (cls) {
        case MC::Double:  return InspectDType::Float64;
        case MC::Single:  return InspectDType::Float32;
        case MC::Int8:    return InspectDType::Int8;
        case MC::Uint8:   return InspectDType::UInt8;
        case MC::Int16:   return InspectDType::Int16;
        case MC::Uint16:  return InspectDType::UInt16;
        case MC::Int32:   return InspectDType::Int32;
        case MC::Uint32:  return InspectDType::UInt32;
        case MC::Int64:   return InspectDType::Int64;
        case MC::Uint64:  return InspectDType::UInt64;
        case MC::Logical: return InspectDType::Logical;
        case MC::Char:    return InspectDType::Char;
        case MC::Cell:    return InspectDType::Cell;
        case MC::Struct:  return InspectDType::Struct;
        case MC::Object:  return InspectDType::Object;
        case MC::Sparse:  return InspectDType::Float64;
    }
    return InspectDType::Opaque;
}

keel::String FormatMatDims(keel::ArrayRef<keel::usize> dims) {
    keel::Array<keel::u64> u64Dims{};
    u64Dims.reserve(dims.size());
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        u64Dims.push_back(keel::as<keel::u64>(dims[i]));
    }
    return FormatDimensionsText(u64Dims.as_ref());
}

keel::f64 ReadMatNumericAt(const keel::matfile::MatArray& arr, keel::usize idx, bool imagPart) noexcept {
    using MC = keel::matfile::MatClass;
    if (imagPart) {
        if (!arr.is_complex || arr.imag_data.empty()) {
            return 0.0;
        }
        switch (arr.kind) {
            case MC::Double: {
                auto s = arr.imag_f64();
                return idx < s.size() ? s[idx] : 0.0;
            }
            case MC::Single: {
                auto s = arr.imag_f32();
                return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0;
            }
            default:
                return 0.0;
        }
    }
    switch (arr.kind) {
        case MC::Double:  { auto s = arr.as_f64();     return idx < s.size() ? s[idx] : 0.0; }
        case MC::Single:  { auto s = arr.as_f32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int8:    { auto s = arr.as_i8();      return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint8:   { auto s = arr.as_u8();      return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int16:   { auto s = arr.as_i16();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint16:  { auto s = arr.as_u16();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int32:   { auto s = arr.as_i32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint32:  { auto s = arr.as_u32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int64:   { auto s = arr.as_i64();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint64:  { auto s = arr.as_u64();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Logical: { auto s = arr.as_logical(); return idx < s.size() ? (s[idx] != 0u ? 1.0 : 0.0) : 0.0; }
        default:
            return 0.0;
    }
}

const keel::matfile::MatArray* TraverseMatSubPath(
    const keel::matfile::MatArray& topVar,
    keel::ArrayRef<InspectStep> subSteps,
    keel::Optional<keel::usize>& outPendingStructElemIdx
) noexcept {
    outPendingStructElemIdx = keel::kNullOpt;
    const keel::matfile::MatArray* cur = &topVar;
    for (keel::usize i = 0u; i < subSteps.size(); ++i) {
        if (!cur) {
            return nullptr;
        }
        const auto& st = subSteps[i];
        using MC = keel::matfile::MatClass;
        if (cur->kind == MC::Cell) {
            if (st.kind != InspectStepKind::Index) {
                return nullptr;
            }
            auto cellOpt = cur->cell(keel::as<keel::usize>(st.index));
            if (!cellOpt.has_value()) {
                return nullptr;
            }
            cur = &cellOpt.value();
        } else if (cur->kind == MC::Struct || cur->kind == MC::Object) {
            if (st.kind == InspectStepKind::Index) {
                const keel::usize elemIdx = keel::as<keel::usize>(st.index);
                if (elemIdx >= cur->numel()) {
                    return nullptr;
                }
                if (i + 1u >= subSteps.size()) {
                    outPendingStructElemIdx = elemIdx;
                    return cur;
                }
                if (subSteps[i + 1u].kind != InspectStepKind::Child) {
                    return nullptr;
                }
                auto fldOpt = cur->field(subSteps[i + 1u].name.as_ref(), elemIdx);
                if (!fldOpt.has_value()) {
                    return nullptr;
                }
                cur = &fldOpt.value();
                ++i;
            } else {
                auto fldOpt = cur->field(st.name.as_ref(), 0u);
                if (!fldOpt.has_value()) {
                    return nullptr;
                }
                cur = &fldOpt.value();
            }
        } else {
            return nullptr;
        }
    }
    return cur;
}

keel::String SummarizeMatArrayPreview(const keel::matfile::MatArray& arr) {
    using MC = keel::matfile::MatClass;
    if (arr.kind == MC::Char) {
        keel::String s = arr.to_utf8();
        if (s.size() > 64u) {
            keel::String trunc = keel::String::from(s.as_ref().substr(0u, 61u));
            trunc.append("...");
            return keel::format("'{}'", trunc.as_ref());
        }
        return keel::format("'{}'", s.as_ref());
    }
    if (arr.is_numeric() || arr.kind == MC::Logical) {
        const keel::usize n = arr.numel();
        if (n == 0u) {
            return keel::String::from("[]");
        }
        if (n == 1u) {
            keel::String re = FormatInspectNumber(ReadMatNumericAt(arr, 0u, false));
            if (arr.is_complex) {
                const keel::f64 im = ReadMatNumericAt(arr, 0u, true);
                return keel::format("{}{}{}i", re.as_ref(), im >= 0.0 ? "+" : "", FormatInspectNumber(im).as_ref());
            }
            return re;
        }
        keel::String out = keel::String::from("[");
        const keel::usize show = n < 4u ? n : 4u;
        for (keel::usize i = 0u; i < show; ++i) {
            if (i > 0u) out.append(", ");
            out.append(FormatInspectNumber(ReadMatNumericAt(arr, i, false)).as_ref());
        }
        if (n > show) {
            out.append(", ...");
        }
        out.push_back(']');
        return out;
    }
    if (arr.kind == MC::Struct || arr.kind == MC::Object) {
        return keel::format("{} fields", arr.num_fields());
    }
    if (arr.kind == MC::Cell) {
        return keel::format("{} cells", arr.num_cells());
    }
    return keel::String::from("<sparse>");
}

const keel::matfile::MatArray* EnsureMatTopVar(LoadedTarget& target, keel::StringRef varName) {
    for (keel::usize i = 0u; i < target.matVars.size(); ++i) {
        if (target.matVars[i].name.as_ref() == varName) {
            return &target.matVars[i].array;
        }
    }
    auto varRes = target.hasFullBytesInMemory
        ? keel::matfile::decode_variable(target.inMemoryBytes.as_ref(), varName)
        : keel::matfile::read_file_variable(target.diskPath.as_ref(), varName);
    if (!varRes) {
        return nullptr;
    }
    if (target.matVars.size() >= 12u) {
        target.matVars.erase(0u);
    }
    LoadedTarget::CachedMatVar slot{};
    slot.name = keel::String::from(varName);
    slot.array = keel::move(varRes.value().value);
    target.matVars.push_back(keel::move(slot));
    return &target.matVars.back().array;
}

} // namespace

#endif // GUIKIT_INSPECTOR_HAS_MATFILE

bool OpenMatTarget(LoadedTarget& target) {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    auto tocRes = target.hasFullBytesInMemory
        ? keel::matfile::decode_toc(target.inMemoryBytes.as_ref())
        : keel::matfile::read_file_toc(target.diskPath.as_ref());
    if (!tocRes) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to parse MAT table of contents");
        return false;
    }
    target.matToc = keel::move(tocRes.value());
    target.hasMatToc = true;
    target.ok = true;
    return true;
#else
    target.ok = false;
    target.errorMsg = keel::String::from("MAT support not compiled in");
    return false;
#endif
}

bool MatchMatScalarStringPrefix(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::String& outDisplayName,
    keel::String& outUtf8
) {
    outConsumedSteps = 0u;
    outDisplayName.clear();
    outUtf8.clear();
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (subPath.empty() || subPath[0].kind != InspectStepKind::Child) {
        return false;
    }
    const auto* topArr = EnsureMatTopVar(target, subPath[0].name.as_ref());
    if (!topArr) {
        return false;
    }
    for (keel::usize len = 1u; len <= subPath.size(); ++len) {
        if (subPath[len - 1u].kind == InspectStepKind::Cell) {
            break;
        }
        keel::Optional<keel::usize> elemIdx{};
        const auto* arr = TraverseMatSubPath(*topArr, subPath.slice(1u, len - 1u), elemIdx);
        if (!arr) {
            break;
        }
        if (elemIdx.has_value()) {
            continue;
        }
        if (arr->kind == keel::matfile::MatClass::Char &&
            arr->dims.size() <= 2u &&
            arr->rows() == 1u &&
            !arr->is_empty()) {
            outConsumedSteps = len;
            outDisplayName = subPath[len - 1u].kind == InspectStepKind::Child
                ? subPath[len - 1u].name.clone()
                : keel::format("[{}]", subPath[len - 1u].index + 1u);
            outUtf8 = arr->to_utf8();
            return true;
        }
    }
    return false;
#else
    keel::discard(target);
    keel::discard(subPath);
    return false;
#endif
}

InspectNodeSnapshot ComputeMatNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (subPath.empty()) {
        snap.ok = true;
        snap.kind = InspectNodeKind::Container;
        snap.title = target.displayName.clone();
        keel::StringRef verStr = "MAT v7";
        if (target.matToc.version == keel::matfile::MatVersion::V4) verStr = "MAT v4";
        else if (target.matToc.version == keel::matfile::MatVersion::V6) verStr = "MAT v6";
        else if (target.matToc.version == keel::matfile::MatVersion::V73) verStr = "MAT v7.3";
        snap.formatBadge = keel::String::from(verStr);
        snap.viewMask = InspectViewMask::Container | InspectViewMask::Hex;
        snap.binary.totalBytes = target.totalByteSize;
        snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
        snap.subtitle = keel::format("{} variables", target.matToc.vars.size());

        if (!target.matToc.header_text.empty()) {
            PushAttr(snap.attributes, "Header", target.matToc.header_text.as_ref().trim());
        }
        PushAttr(snap.attributes, "Version", verStr);
        PushAttr(snap.attributes, "Endian", target.matToc.big_endian ? "Big-Endian" : "Little-Endian");

        for (keel::usize i = 0u; i < target.matToc.vars.size(); ++i) {
            const auto& v = target.matToc.vars[i];
            InspectChildItem item{};
            item.name = v.name.clone();
            item.step.kind = InspectStepKind::Child;
            item.step.name = v.name.clone();
            item.dtype = MapMatClass(v.kind, v.is_complex);
            item.kind = (v.kind == keel::matfile::MatClass::Struct ||
                         v.kind == keel::matfile::MatClass::Cell ||
                         v.kind == keel::matfile::MatClass::Object)
                ? InspectNodeKind::Container
                : InspectNodeKind::Tensor;
            item.typeLabel = !v.class_name.empty()
                ? v.class_name.clone()
                : keel::String::from(InspectDTypeName(item.dtype));
            item.dimsLabel = FormatMatDims(v.dims.as_ref());
            item.byteSize = keel::as<keel::u64>(v.approx_uncompressed_bytes);
            snap.children.push_back(keel::move(item));
        }
        return snap;
    }

    const auto* topArr = EnsureMatTopVar(target, subPath[0].name.as_ref());
    if (!topArr) {
        snap.errorMsg = keel::format("Variable '{}' not found", subPath[0].name.as_ref());
        return snap;
    }
    keel::Optional<keel::usize> structElemIdx{};
    const auto* arr = TraverseMatSubPath(*topArr, subPath.slice(1u, subPath.size() - 1u), structElemIdx);
    if (!arr) {
        snap.errorMsg = keel::String::from("Invalid MAT nested path");
        return snap;
    }

    using MC = keel::matfile::MatClass;
    snap.ok = true;
    snap.title = (subPath.back().kind == InspectStepKind::Child)
        ? subPath.back().name.clone()
        : keel::format("[{}]", subPath.back().index + 1u);
    snap.formatBadge = keel::String::from("MAT");

    if (arr->kind == MC::Cell) {
        snap.kind = InspectNodeKind::Container;
        snap.viewMask = InspectViewMask::Container;
        snap.subtitle = keel::format("{} cell", FormatMatDims(arr->dims.as_ref()).as_ref());
        const keel::usize n = arr->num_cells();
        for (keel::usize i = 0u; i < n; ++i) {
            auto cOpt = arr->cell(i);
            if (!cOpt.has_value()) continue;
            const auto& cArr = cOpt.value();
            InspectChildItem item{};
            item.name = keel::format("{{{}}}", i + 1u);
            item.step.kind = InspectStepKind::Index;
            item.step.index = keel::as<keel::u64>(i);
            item.dtype = MapMatClass(cArr.kind, cArr.is_complex);
            item.kind = (cArr.kind == MC::Struct || cArr.kind == MC::Cell || cArr.kind == MC::Object)
                ? InspectNodeKind::Container
                : InspectNodeKind::Tensor;
            item.typeLabel = keel::String::from(InspectDTypeName(item.dtype));
            item.dimsLabel = FormatMatDims(cArr.dims.as_ref());
            item.preview = SummarizeMatArrayPreview(cArr);
            snap.children.push_back(keel::move(item));
        }
        return snap;
    }

    if (arr->kind == MC::Struct || arr->kind == MC::Object) {
        snap.kind = InspectNodeKind::Container;
        snap.viewMask = InspectViewMask::Container;
        const keel::usize elemCount = arr->numel();
        const auto fnames = arr->field_names();
        snap.subtitle = keel::format(
            "{} {} ({} fields)",
            FormatMatDims(arr->dims.as_ref()).as_ref(),
            arr->kind == MC::Object ? arr->object_class_name() : keel::StringRef("struct"),
            fnames.size()
        );
        if (elemCount <= 1u || structElemIdx.has_value()) {
            const keel::usize targetElem = structElemIdx.value_or(0u);
            for (keel::usize f = 0u; f < fnames.size(); ++f) {
                auto fOpt = arr->field(targetElem, f);
                InspectChildItem item{};
                item.name = fnames[f].clone();
                item.step.kind = InspectStepKind::Child;
                item.step.name = fnames[f].clone();
                if (fOpt.has_value()) {
                    const auto& fa = fOpt.value();
                    item.dtype = MapMatClass(fa.kind, fa.is_complex);
                    item.kind = (fa.kind == MC::Struct || fa.kind == MC::Cell || fa.kind == MC::Object)
                        ? InspectNodeKind::Container
                        : InspectNodeKind::Tensor;
                    item.typeLabel = fa.kind == MC::Object
                        ? keel::String::from(fa.object_class_name())
                        : keel::String::from(InspectDTypeName(item.dtype));
                    item.dimsLabel = FormatMatDims(fa.dims.as_ref());
                    item.preview = SummarizeMatArrayPreview(fa);
                }
                snap.children.push_back(keel::move(item));
            }
        } else {
            const keel::usize cap = elemCount < 512u ? elemCount : 512u;
            for (keel::usize e = 0u; e < cap; ++e) {
                InspectChildItem item{};
                item.name = keel::format("({})", e + 1u);
                item.step.kind = InspectStepKind::Index;
                item.step.index = keel::as<keel::u64>(e);
                item.kind = InspectNodeKind::Container;
                item.dtype = InspectDType::Struct;
                item.typeLabel = keel::String::from("struct element");
                item.dimsLabel = keel::String::from("1x1");
                item.preview = keel::format("{} fields", fnames.size());
                snap.children.push_back(keel::move(item));
            }
        }
        return snap;
    }

    snap.kind = InspectNodeKind::Tensor;
    snap.viewMask = InspectViewMask::Tensor;
    snap.tensor.dtype = MapMatClass(arr->kind, arr->is_complex);
    snap.tensor.isComplex = arr->is_complex;
    snap.tensor.readOnly = true;
    for (keel::usize d = 0u; d < arr->dims.size(); ++d) {
        snap.tensor.dims.push_back(keel::as<keel::u64>(arr->dims[d]));
    }
    snap.subtitle = keel::format(
        "{} {}{}",
        FormatDimensionsText(snap.tensor.dims.as_ref()).as_ref(),
        InspectDTypeName(snap.tensor.dtype),
        arr->is_complex ? " (complex)" : ""
    );

    if (arr->is_numeric() && !arr->is_complex) {
        const keel::u64 n = snap.tensor.Numel();
        if (snap.tensor.dims.size() <= 2u && n >= 32u) {
            const keel::u64 r = snap.tensor.dims.size() >= 1u ? snap.tensor.dims[0] : 1u;
            const keel::u64 c = snap.tensor.dims.size() >= 2u ? snap.tensor.dims[1] : 1u;
            const bool colFrames = r >= c;
            const keel::u64 frames = colFrames ? r : c;
            const keel::u32 chs = keel::as<keel::u32>(colFrames ? c : r);
            if (chs >= 1u && chs <= 16u && frames >= 32u) {
                snap.viewMask |= InspectViewMask::Signal;
                snap.signal.sampleRate = 1000.0;
                snap.signal.totalFrames = frames;
                snap.signal.channels = chs;
                snap.signal.bitsPerSample = keel::as<keel::u32>(keel::matfile::class_element_bytes(arr->kind) * 8u);
                snap.signal.durationSec = keel::as<keel::f64>(frames) / 1000.0;
                snap.signal.formatLabel = keel::String::from("MAT Signal");
            }
        }
        if ((snap.tensor.dims.size() == 2u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u) ||
            (snap.tensor.dims.size() == 3u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u &&
             (snap.tensor.dims[2] == 1u || snap.tensor.dims[2] == 3u || snap.tensor.dims[2] == 4u))) {
            snap.viewMask |= InspectViewMask::Image;
            snap.image.height = keel::as<keel::u32>(snap.tensor.dims[0]);
            snap.image.width = keel::as<keel::u32>(snap.tensor.dims[1]);
            snap.image.channels = snap.tensor.dims.size() == 3u ? keel::as<keel::u32>(snap.tensor.dims[2]) : 1u;
            snap.image.pageCount = 1u;
            snap.image.sampleFormat = ImageSampleFormat::Float32;
            snap.image.formatLabel = keel::String::from("MAT Matrix");
        }
    }
    return snap;
#else
    keel::discard(target);
    keel::discard(subPath);
    snap.errorMsg = keel::String::from("MAT support unavailable");
    return snap;
#endif
}

bool ComputeMatTensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
) {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (subPath.empty()) return false;
    const auto* topArr = EnsureMatTopVar(target, subPath[0].name.as_ref());
    if (!topArr) return false;
    keel::Optional<keel::usize> elemIdx{};
    const auto* arr = TraverseMatSubPath(*topArr, subPath.slice(1u, subPath.size() - 1u), elemIdx);
    if (!arr || elemIdx.has_value()) return false;

    keel::Array<keel::u64> dims{};
    for (keel::usize d = 0u; d < arr->dims.size(); ++d) {
        dims.push_back(keel::as<keel::u64>(arr->dims[d]));
    }
    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(dims.as_ref());
    const keel::u64 maxRows = norm.rowDim < dims.size() ? dims[norm.rowDim] : 1u;
    const keel::u64 maxCols = dims.size() == 1u
        ? (norm.colDim == 0u ? dims[0] : 1u)
        : (norm.colDim < dims.size() ? dims[norm.colDim] : 1u);
    if (startRow >= maxRows || startCol >= maxCols) {
        outTile = InspectTensorTile{};
        return true;
    }
    const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
    const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);
    outTile = InspectTensorTile{};
    outTile.startRow = startRow;
    outTile.startCol = startCol;
    outTile.rowCount = rCnt;
    outTile.colCount = cCnt;
    const keel::usize total = keel::as<keel::usize>(rCnt) * cCnt;

    if (arr->kind == keel::matfile::MatClass::Char) {
        outTile.hasStrings = true;
        outTile.stringValues.resize(total);
        const auto u16s = arr->as_utf16();
        for (keel::u32 r = 0u; r < rCnt; ++r) {
            for (keel::u32 c = 0u; c < cCnt; ++c) {
                const keel::u64 rr = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                const keel::u64 cc = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                const keel::usize idx = keel::as<keel::usize>(cc * (dims.empty() ? 1u : dims[0]) + rr);
                if (idx < u16s.size()) {
                    const char ch = (u16s[idx] >= 32u && u16s[idx] < 127u)
                        ? keel::as<char>(u16s[idx])
                        : '?';
                    outTile.stringValues[keel::as<keel::usize>(r) * cCnt + c].push_back(ch);
                }
            }
        }
        return true;
    }

    outTile.isComplex = arr->is_complex;
    outTile.realValues.resize(total);
    if (arr->is_complex) {
        outTile.imagValues.resize(total);
    }
    for (keel::u32 r = 0u; r < rCnt; ++r) {
        for (keel::u32 c = 0u; c < cCnt; ++c) {
            keel::usize linear = 0u;
            keel::usize stride = 1u;
            for (keel::usize d = 0u; d < dims.size(); ++d) {
                keel::u64 coord = 0u;
                if (d == norm.rowDim) coord = startRow + r;
                else if (d == norm.colDim) coord = startCol + c;
                else if (d < norm.fixedIndices.size()) coord = norm.fixedIndices[d];
                linear += keel::as<keel::usize>(coord) * stride;
                stride *= keel::as<keel::usize>(dims[d] > 0u ? dims[d] : 1u);
            }
            const keel::usize outIdx = keel::as<keel::usize>(r) * cCnt + c;
            outTile.realValues[outIdx] = ReadMatNumericAt(*arr, linear, false);
            if (arr->is_complex) {
                outTile.imagValues[outIdx] = ReadMatNumericAt(*arr, linear, true);
            }
        }
    }
    return true;
#else
    keel::discard(target);
    keel::discard(subPath);
    keel::discard(slice);
    keel::discard(startRow);
    keel::discard(startCol);
    keel::discard(rowCount);
    keel::discard(colCount);
    keel::discard(outTile);
    return false;
#endif
}

} // namespace guikit::inspector::detail
