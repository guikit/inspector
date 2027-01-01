#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"
#include "keel/number.h"

namespace guikit::inspector::detail {

namespace {

// ---------------------------------------------------------------------------
// JSON Helpers
// ---------------------------------------------------------------------------

keel::StringRef JsonKindLabel(const keel::json::Value& v) noexcept {
    if (v.is_object()) return "object";
    if (v.is_array())  return "array";
    if (v.is_string()) return "string";
    if (v.is_bool())   return "boolean";
    if (v.is_int() || v.is_uint()) return "integer";
    if (v.is_double()) return "number";
    return "null";
}

InspectDType JsonKindDType(const keel::json::Value& v) noexcept {
    if (v.is_object()) return InspectDType::Struct;
    if (v.is_array())  return InspectDType::Cell;
    if (v.is_string()) return InspectDType::String;
    if (v.is_bool())   return InspectDType::Logical;
    if (v.is_int())    return InspectDType::Int64;
    if (v.is_uint())   return InspectDType::UInt64;
    if (v.is_double()) return InspectDType::Float64;
    return InspectDType::Opaque;
}

keel::String FormatJsonScalar(const keel::json::Value& v) {
    if (v.is_null()) return keel::String::from("null");
    if (v.is_bool()) return keel::String::from(v.bool_or() ? "true" : "false");
    if (v.is_int())  return keel::format("{}", v.i64_or());
    if (v.is_uint()) return keel::format("{}", v.u64_or());
    if (v.is_double()) return FormatInspectNumber(v.f64_or());
    if (v.is_string()) {
        const keel::StringRef s = v.str_or();
        if (s.size() > 80u) {
            return keel::format("\"{}...\"", s.substr(0u, 77u));
        }
        return keel::format("\"{}\"", s);
    }
    return keel::String{};
}

keel::String SummarizeJsonPreview(const keel::json::Value& v) {
    if (v.is_object()) {
        const auto* members = v.as_object();
        if (!members || members->empty()) return keel::String::from("{}");
        keel::String out = keel::String::from("{ ");
        const keel::usize n = members->size() < 3u ? members->size() : 3u;
        for (keel::usize i = 0u; i < n; ++i) {
            if (i > 0u) out.append(", ");
            out.append((*members)[i].key.as_ref());
        }
        if (members->size() > n) out.append(", ...");
        out.append(" }");
        return out;
    }
    if (v.is_array()) {
        const auto* arr = v.as_array();
        if (!arr || arr->empty()) return keel::String::from("[]");
        keel::String out = keel::String::from("[");
        const keel::usize n = arr->size() < 4u ? arr->size() : 4u;
        for (keel::usize i = 0u; i < n; ++i) {
            if (i > 0u) out.append(", ");
            const auto& el = (*arr)[i];
            if (el.is_object()) out.append("{...}");
            else if (el.is_array()) out.append("[...]");
            else out.append(FormatJsonScalar(el).as_ref());
        }
        if (arr->size() > n) out.append(", ...");
        out.push_back(']');
        return out;
    }
    return FormatJsonScalar(v);
}

const keel::json::Value* TraverseJsonPath(
    const keel::json::Value& root,
    keel::ArrayRef<InspectStep> subPath
) noexcept {
    const keel::json::Value* cur = &root;
    for (keel::usize i = 0u; i < subPath.size(); ++i) {
        if (!cur) return nullptr;
        const auto& st = subPath[i];
        if (cur->is_object() && st.kind == InspectStepKind::Child) {
            cur = cur->find(st.name.as_ref());
        } else if (cur->is_array() && st.kind == InspectStepKind::Index) {
            cur = cur->try_at(keel::as<keel::usize>(st.index));
        } else {
            return nullptr;
        }
    }
    return cur;
}

/// Checks if a JSON array is either a 1D/2D numeric array or an array of objects suitable for Table grid view.
bool AnalyzeJsonArrayTabular(
    const keel::json::Value& arrVal,
    InspectTensorMeta& outMeta
) {
    const auto* arr = arrVal.as_array();
    if (!arr || arr->empty()) return false;

    // Case 1: Array of objects -> Named-column Table!
    if ((*arr)[0].is_object()) {
        keel::Array<keel::String> colNames{};
        const keel::usize scanRows = arr->size() < 64u ? arr->size() : 64u;
        for (keel::usize r = 0u; r < scanRows; ++r) {
            if (!(*arr)[r].is_object()) return false;
            const auto* obj = (*arr)[r].as_object();
            if (!obj) continue;
            for (keel::usize m = 0u; m < obj->size(); ++m) {
                const keel::StringRef k = (*obj)[m].key.as_ref();
                bool exists = false;
                for (keel::usize c = 0u; c < colNames.size(); ++c) {
                    if (colNames[c].as_ref() == k) {
                        exists = true;
                        break;
                    }
                }
                if (!exists && colNames.size() < 64u) {
                    colNames.push_back(keel::String::from(k));
                }
            }
        }
        if (colNames.empty()) return false;
        outMeta = InspectTensorMeta{};
        outMeta.dtype = InspectDType::Table;
        outMeta.isTable = true;
        outMeta.readOnly = true;
        outMeta.dims.push_back(keel::as<keel::u64>(arr->size()));
        outMeta.dims.push_back(keel::as<keel::u64>(colNames.size()));
        for (keel::usize c = 0u; c < colNames.size(); ++c) {
            InspectTableColumn tc{};
            tc.name = keel::move(colNames[c]);
            outMeta.tableColumns.push_back(keel::move(tc));
        }
        return true;
    }

    // Case 2: 1D numeric array `[1.0, 2.0, ...]`
    if ((*arr)[0].is_number()) {
        const keel::usize checkN = arr->size() < 128u ? arr->size() : 128u;
        for (keel::usize i = 0u; i < checkN; ++i) {
            if (!(*arr)[i].is_number()) return false;
        }
        outMeta = InspectTensorMeta{};
        outMeta.dtype = InspectDType::Float64;
        outMeta.readOnly = true;
        outMeta.dims.push_back(keel::as<keel::u64>(arr->size()));
        outMeta.dims.push_back(1u);
        return true;
    }

    // Case 3: 2D numeric matrix `[[1, 2], [3, 4]]`
    if ((*arr)[0].is_array()) {
        const auto* firstRow = (*arr)[0].as_array();
        if (!firstRow || firstRow->empty() || !(*firstRow)[0].is_number()) return false;
        const keel::usize cols = firstRow->size();
        const keel::usize checkR = arr->size() < 64u ? arr->size() : 64u;
        for (keel::usize r = 0u; r < checkR; ++r) {
            const auto* rowArr = (*arr)[r].as_array();
            if (!rowArr || rowArr->size() != cols) return false;
            const keel::usize checkC = cols < 32u ? cols : 32u;
            for (keel::usize c = 0u; c < checkC; ++c) {
                if (!(*rowArr)[c].is_number()) return false;
            }
        }
        outMeta = InspectTensorMeta{};
        outMeta.dtype = InspectDType::Float64;
        outMeta.readOnly = true;
        outMeta.dims.push_back(keel::as<keel::u64>(arr->size()));
        outMeta.dims.push_back(keel::as<keel::u64>(cols));
        return true;
    }

    return false;
}

#if defined(GUIKIT_INSPECTOR_HAS_XML)
const keel::xml::Node* TraverseXmlPath(
    const keel::xml::Node& root,
    keel::ArrayRef<InspectStep> subPath
) noexcept {
    const keel::xml::Node* cur = &root;
    for (keel::usize i = 0u; i < subPath.size(); ++i) {
        if (!cur) return nullptr;
        const auto& st = subPath[i];
        const auto children = cur->children();
        if (st.kind == InspectStepKind::Index) {
            const keel::usize idx = keel::as<keel::usize>(st.index);
            if (idx >= children.size()) return nullptr;
            cur = &children[idx];
        } else {
            const keel::xml::Node* found = nullptr;
            for (keel::usize ci = 0u; ci < children.size(); ++ci) {
                if (children[ci].qname() == st.name.as_ref()) {
                    found = &children[ci];
                    break;
                }
            }
            if (!found) return nullptr;
            cur = found;
        }
    }
    return cur;
}
#endif

} // namespace

bool OpenJsonTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
    if (!OpenTextOrMarkdownTarget(target, false, virtualReader)) {
        return false;
    }
    if (target.totalByteSize > kMaxStructuredDomBytes) {
        target.jsonParsed = false;
        target.domSkippedLargeFile = true;
        target.ok = true;
        return true;
    }
    if (!EnsureAllTargetBytes(target, virtualReader)) {
        return false;
    }
    auto utf8Res = keel::decode_text_to_utf8_auto(target.inMemoryBytes.as_ref(), &target.textEnc, true);
    if (!utf8Res) {
        target.ok = false;
        target.errorMsg = keel::String::from("Invalid text encoding in JSON file");
        return false;
    }
    keel::json::ParseOptions popts{};
    popts.allow_comments = true;
    popts.allow_trailing_commas = true;
    auto jRes = keel::json::parse_value(utf8Res.value().as_ref(), popts);
    if (!jRes) {
        // Still allow viewing/fixing malformed JSON in TextInspector!
        target.jsonParsed = false;
        target.kind = DetectedFormat::Text;
        target.ok = true;
        return true;
    }
    target.jsonRoot = keel::move(jRes.value());
    target.jsonParsed = true;
    target.ok = true;
    return true;
}

InspectNodeSnapshot ComputeJsonNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
    InspectNodeSnapshot snap{};
    if (!target.jsonParsed) {
        snap = ComputeTextOrMarkdownNode(target, false);
        snap.formatBadge = keel::String::from("JSON");
        snap.text.languageHint = keel::String::from("json");
        if (target.domSkippedLargeFile) {
            PushAttr(
                snap.attributes,
                "StructuredDOM",
                "Skipped (> 32 MiB) — streaming in windowed Text & Hex mode"
            );
        }
        return snap;
    }

    const keel::json::Value* node = TraverseJsonPath(target.jsonRoot, subPath);
    if (!node) {
        snap.errorMsg = keel::String::from("JSON path not found");
        return snap;
    }

    snap.ok = true;
    snap.title = subPath.empty()
        ? target.displayName.clone()
        : (subPath.back().kind == InspectStepKind::Child
               ? subPath.back().name.clone()
               : keel::format("[{}]", subPath.back().index));
    snap.formatBadge = keel::String::from("JSON");

    if (subPath.empty()) {
        snap.viewMask |= InspectViewMask::Text | InspectViewMask::Hex;
        snap.text.encoding = target.textEnc.encoding;
        snap.text.eol = target.textEnc.eol;
        snap.text.hasBom = target.textEnc.bom_bytes > 0u;
        snap.text.writable = target.isDiskFile;
        snap.text.totalBytes = target.totalByteSize;
        snap.text.lineCount = target.textLineCount;
        snap.text.languageHint = keel::String::from("json");
        snap.binary.totalBytes = target.totalByteSize;
        snap.binary.mimeType = keel::String::from("application/json");
    }

    if (node->is_object()) {
        snap.kind = InspectNodeKind::Container;
        snap.viewMask |= InspectViewMask::Container;
        const auto* members = node->as_object();
        const keel::usize n = members ? members->size() : 0u;
        snap.subtitle = keel::format("JSON object ({} keys)", n);
        for (keel::usize i = 0u; i < n; ++i) {
            const auto& m = (*members)[i];
            InspectChildItem item{};
            item.name = m.key.clone();
            item.step.kind = InspectStepKind::Child;
            item.step.name = m.key.clone();
            item.dtype = JsonKindDType(m.value);
            item.typeLabel = keel::String::from(JsonKindLabel(m.value));
            if (m.value.is_object()) {
                item.kind = InspectNodeKind::Container;
                item.dimsLabel = keel::format("{} keys", m.value.size());
                item.canDrill = true;
            } else if (m.value.is_array()) {
                item.kind = InspectNodeKind::Container;
                item.dimsLabel = keel::format("[{}]", m.value.size());
                item.canDrill = true;
            } else {
                item.kind = InspectNodeKind::Container;
                item.dimsLabel = keel::String::from("scalar");
                item.canDrill = false;
            }
            item.preview = SummarizeJsonPreview(m.value);
            snap.children.push_back(keel::move(item));
        }
        return snap;
    }

    if (node->is_array()) {
        const auto* arr = node->as_array();
        const keel::usize n = arr ? arr->size() : 0u;
        InspectTensorMeta tabMeta{};
        const bool hasTableOrTensor = AnalyzeJsonArrayTabular(*node, tabMeta);

        snap.kind = InspectNodeKind::Container;
        snap.viewMask |= InspectViewMask::Container;
        if (hasTableOrTensor) {
            snap.tensor = keel::move(tabMeta);
            snap.viewMask |= InspectViewMask::Tensor;
            if (!subPath.empty() && snap.tensor.isTable) {
                snap.kind = InspectNodeKind::Table;
            }
        }
        snap.subtitle = keel::format("JSON array ({} items)", n);
        const keel::usize cap = n < 4096u ? n : 4096u;
        for (keel::usize i = 0u; i < cap; ++i) {
            const auto& el = (*arr)[i];
            InspectChildItem item{};
            item.name = keel::format("[{}]", i);
            item.step.kind = InspectStepKind::Index;
            item.step.index = keel::as<keel::u64>(i);
            item.dtype = JsonKindDType(el);
            item.typeLabel = keel::String::from(JsonKindLabel(el));
            item.dimsLabel = el.is_object()
                ? keel::format("{} keys", el.size())
                : (el.is_array() ? keel::format("[{}]", el.size()) : keel::String::from("scalar"));
            item.preview = SummarizeJsonPreview(el);
            item.canDrill = el.is_object() || el.is_array();
            snap.children.push_back(keel::move(item));
        }
        return snap;
    }

    snap.kind = InspectNodeKind::Container;
    snap.viewMask |= InspectViewMask::Container;
    PushAttr(snap.attributes, "Type", JsonKindLabel(*node));
    PushAttr(snap.attributes, "Value", FormatJsonScalar(*node).as_ref());
    snap.subtitle = FormatJsonScalar(*node);
    return snap;
}

bool ComputeJsonTensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
) {
    if (!target.jsonParsed) return false;
    const keel::json::Value* node = TraverseJsonPath(target.jsonRoot, subPath);
    if (!node || !node->is_array()) return false;

    InspectTensorMeta meta{};
    if (!AnalyzeJsonArrayTabular(*node, meta)) return false;

    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(meta.dims.as_ref());
    const keel::u64 maxRows = meta.RowsForAxes(norm.rowDim);
    const keel::u64 maxCols = meta.ColsForAxes(norm.colDim);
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
    const auto* arr = node->as_array();

    if (meta.isTable) {
        outTile.hasStrings = true;
        outTile.stringValues.resize(total);
        for (keel::u32 r = 0u; r < rCnt; ++r) {
            for (keel::u32 c = 0u; c < cCnt; ++c) {
                const keel::u64 objIdx = norm.rowDim == 0u ? (startRow + r) : (startCol + c);
                const keel::u64 colIdx = norm.rowDim == 0u ? (startCol + c) : (startRow + r);
                if (objIdx < arr->size() && colIdx < meta.tableColumns.size()) {
                    const keel::StringRef key = meta.tableColumns[keel::as<keel::usize>(colIdx)].name.as_ref();
                    if (const auto* f = (*arr)[keel::as<keel::usize>(objIdx)].find(key)) {
                        outTile.stringValues[keel::as<keel::usize>(r) * cCnt + c] =
                            f->is_string() ? keel::String::from(f->str_or()) : SummarizeJsonPreview(*f);
                    }
                }
            }
        }
        return true;
    }

    outTile.realValues.resize(total);
    for (keel::u32 r = 0u; r < rCnt; ++r) {
        for (keel::u32 c = 0u; c < cCnt; ++c) {
            const keel::u64 rr = norm.rowDim == 0u ? (startRow + r) : (startCol + c);
            const keel::u64 cc = norm.rowDim == 0u ? (startCol + c) : (startRow + r);
            keel::f64 val = 0.0;
            if (rr < arr->size()) {
                const auto& el = (*arr)[keel::as<keel::usize>(rr)];
                if (el.is_number() && cc == 0u) {
                    val = el.f64_or();
                } else if (el.is_array()) {
                    if (const auto* sub = el.try_at(keel::as<keel::usize>(cc))) {
                        val = sub->f64_or();
                    }
                }
            }
            outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] = val;
        }
    }
    return true;
}

bool OpenXmlTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
    if (!OpenTextOrMarkdownTarget(target, false, virtualReader)) {
        return false;
    }
#if defined(GUIKIT_INSPECTOR_HAS_XML)
    if (target.totalByteSize > kMaxStructuredDomBytes) {
        target.xmlParsed = false;
        target.domSkippedLargeFile = true;
        target.ok = true;
        return true;
    }
    if (!EnsureAllTargetBytes(target, virtualReader)) {
        return false;
    }
    auto utf8Res = keel::decode_text_to_utf8_auto(target.inMemoryBytes.as_ref(), &target.textEnc, true);
    if (!utf8Res) {
        target.ok = false;
        target.errorMsg = keel::String::from("Invalid text encoding in XML file");
        return false;
    }
    auto xRes = keel::xml::parse_node(utf8Res.value().as_ref());
    if (!xRes) {
        target.xmlParsed = false;
        target.kind = DetectedFormat::Text;
        target.ok = true;
        return true;
    }
    target.xmlRoot = keel::move(xRes.value());
    target.xmlParsed = true;
    target.ok = true;
    return true;
#else
    target.kind = DetectedFormat::Text;
    target.ok = true;
    return true;
#endif
}

InspectNodeSnapshot ComputeXmlNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
#if defined(GUIKIT_INSPECTOR_HAS_XML)
    if (!target.xmlParsed) {
        InspectNodeSnapshot snap = ComputeTextOrMarkdownNode(target, false);
        snap.formatBadge = keel::String::from("XML");
        snap.text.languageHint = keel::String::from("xml");
        if (target.domSkippedLargeFile) {
            PushAttr(
                snap.attributes,
                "StructuredDOM",
                "Skipped (> 32 MiB) — streaming in windowed Text & Hex mode"
            );
        }
        return snap;
    }

    InspectNodeSnapshot snap{};
    const keel::xml::Node* node = TraverseXmlPath(target.xmlRoot, subPath);
    if (!node) {
        snap.errorMsg = keel::String::from("XML element path not found");
        return snap;
    }

    snap.ok = true;
    snap.kind = InspectNodeKind::Container;
    snap.title = subPath.empty()
        ? target.displayName.clone()
        : keel::format("<{}>", node->qname());
    snap.formatBadge = keel::String::from("XML");
    snap.viewMask = InspectViewMask::Container;

    if (subPath.empty()) {
        snap.viewMask |= InspectViewMask::Text | InspectViewMask::Hex;
        snap.text.encoding = target.textEnc.encoding;
        snap.text.eol = target.textEnc.eol;
        snap.text.hasBom = target.textEnc.bom_bytes > 0u;
        snap.text.writable = target.isDiskFile;
        snap.text.totalBytes = target.totalByteSize;
        snap.text.lineCount = target.textLineCount;
        snap.text.languageHint = keel::String::from("xml");
        snap.binary.totalBytes = target.totalByteSize;
        snap.binary.mimeType = keel::String::from("application/xml");
    }

    if (!node->qname().empty()) {
        PushAttr(snap.attributes, "(element)", node->qname(), "tag");
    }
    if (!node->namespace_uri().empty()) {
        PushAttr(snap.attributes, "(xmlns)", node->namespace_uri(), "uri");
    }
    const auto attrs = node->attrs();
    for (keel::usize i = 0u; i < attrs.size(); ++i) {
        PushAttr(snap.attributes, attrs[i].qname.as_ref(), attrs[i].value.as_ref(), "attr");
    }
    const keel::StringRef directText = node->text().trim();
    if (!directText.empty()) {
        PushAttr(snap.attributes, "(text)", directText, "text");
    }

    const auto children = node->children();
    for (keel::usize i = 0u; i < children.size(); ++i) {
        const auto& ch = children[i];
        if (!ch.is_element() && !ch.is_cdata() && !ch.is_pi()) {
            continue;
        }
        InspectChildItem item{};
        item.name = ch.is_element()
            ? keel::format("<{}>", ch.qname())
            : (ch.is_cdata() ? keel::String::from("<![CDATA[]]>") : keel::format("<?{}?>", ch.qname()));
        item.step.kind = InspectStepKind::Index;
        item.step.index = keel::as<keel::u64>(i);
        item.kind = InspectNodeKind::Container;
        item.dtype = ch.is_element() ? InspectDType::Struct : InspectDType::String;
        item.typeLabel = keel::String::from(ch.is_element() ? "element" : "cdata");
        item.dimsLabel = keel::format("{} attrs, {} children", ch.attrs().size(), ch.child_count());

        keel::String prev{};
        const auto chAttrs = ch.attrs();
        for (keel::usize ai = 0u; ai < chAttrs.size() && ai < 2u; ++ai) {
            if (!prev.empty()) prev.push_back(' ');
            prev.append(keel::format("{}=\"{}\"", chAttrs[ai].qname.as_ref(), chAttrs[ai].value.as_ref()).as_ref());
        }
        const keel::StringRef ct = ch.text().trim();
        if (!ct.empty()) {
            if (!prev.empty()) prev.append(" -> ");
            prev.append(ct.size() > 64u ? ct.substr(0u, 61u) : ct);
            if (ct.size() > 64u) prev.append("...");
        }
        item.preview = keel::move(prev);
        item.canDrill = ch.is_element() && (ch.child_count() > 0u || !ch.attrs().empty() || !ct.empty());
        snap.children.push_back(keel::move(item));
    }

    snap.subtitle = keel::format(
        "<{}> ({} children, {} attributes)",
        node->qname().empty() ? keel::StringRef("xml") : node->qname(),
        snap.children.size(),
        attrs.size()
    );
    return snap;
#else
    keel::discard(subPath);
    return ComputeTextOrMarkdownNode(target, false);
#endif
}

} // namespace guikit::inspector::detail
