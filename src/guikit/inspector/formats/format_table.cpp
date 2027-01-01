#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"
#include "keel/number.h"

namespace guikit::inspector::detail {

namespace {

#if defined(GUIKIT_INSPECTOR_HAS_CSV)
void PopulateTableFromCsvGrid(LoadedTarget& target, const keel::csv::Grid& grid) {
    target.memStore.Clear();
    if (grid.rows == 0u || grid.cols == 0u) {
        keel::Array<InspectTableColumn> emptyCols{};
        keel::Array<keel::String> emptyCells{};
        target.memStore.PutTable(target.cacheKey.as_ref(), {}, target.displayName.as_ref(), emptyCols.as_ref(), 0u, emptyCells.as_ref());
        return;
    }
    bool firstRowIsHeader = grid.rows >= 2u;
    if (firstRowIsHeader) {
        bool anyTextHeader = false;
        for (keel::usize c = 0u; c < grid.cols; ++c) {
            const keel::StringRef s = grid.cells[0][c].text.as_ref().trim();
            if (!s.empty() && !keel::parse_f64(s)) {
                anyTextHeader = true;
            }
        }
        firstRowIsHeader = anyTextHeader;
    }

    keel::Array<InspectTableColumn> cols{};
    cols.reserve(grid.cols);
    for (keel::usize c = 0u; c < grid.cols; ++c) {
        InspectTableColumn col{};
        if (firstRowIsHeader && !grid.cells[0][c].text.empty()) {
            col.name = grid.cells[0][c].text.clone();
        } else {
            col.name = keel::format("Col {}", c + 1u);
        }
        cols.push_back(keel::move(col));
    }

    const keel::usize startRow = firstRowIsHeader ? 1u : 0u;
    const keel::usize dataRows = grid.rows - startRow;
    keel::Array<keel::String> cells{};
    cells.resize(dataRows * grid.cols);
    for (keel::usize r = 0u; r < dataRows; ++r) {
        for (keel::usize c = 0u; c < grid.cols; ++c) {
            cells[r * grid.cols + c] = grid.cells[startRow + r][c].text.clone();
        }
    }
    target.memStore.PutTable(
        target.cacheKey.as_ref(),
        {},
        target.displayName.as_ref(),
        cols.as_ref(),
        keel::as<keel::u64>(dataRows),
        cells.as_ref()
    );
}
#endif

#if defined(GUIKIT_INSPECTOR_HAS_XLS)
void PopulateWorkbookIntoMemStore(LoadedTarget& target) {
    target.memStore.Clear();
    keel::Array<keel::xls::SheetGrid> sheets{};
    for (keel::i32 idx = 1; idx <= 16; ++idx) {
        keel::xls::SheetSelector sel{};
        sel.index_1based = idx;
        keel::xls::SheetGrid sg = keel::xls::read_workbook(target.inMemoryBytes.as_ref(), sel);
        if (sg.rows == 0u && sg.cols == 0u) {
            break;
        }
        sheets.push_back(keel::move(sg));
    }

    auto registerSheet = [&](keel::ArrayRef<InspectStep> sheetPath,
                             keel::StringRef sheetTitle,
                             const keel::xls::SheetGrid& sg) {
        const bool hdr = sg.rows >= 2u;
        keel::Array<InspectTableColumn> cols{};
        cols.reserve(sg.cols);
        for (keel::usize c = 0u; c < sg.cols; ++c) {
            InspectTableColumn col{};
            if (hdr && sg.cells[0][c].present && !sg.cells[0][c].text.empty()) {
                col.name = sg.cells[0][c].text.clone();
            } else {
                col.name = keel::format("Col {}", c + 1u);
            }
            cols.push_back(keel::move(col));
        }
        const keel::usize r0 = hdr ? 1u : 0u;
        const keel::usize dataRows = sg.rows > r0 ? (sg.rows - r0) : 0u;
        keel::Array<keel::String> cells{};
        cells.resize(dataRows * sg.cols);
        for (keel::usize r = 0u; r < dataRows; ++r) {
            for (keel::usize c = 0u; c < sg.cols; ++c) {
                cells[r * sg.cols + c] = sg.cells[r0 + r][c].text.clone();
            }
        }
        target.memStore.PutTable(
            target.cacheKey.as_ref(),
            sheetPath,
            sheetTitle,
            cols.as_ref(),
            keel::as<keel::u64>(dataRows),
            cells.as_ref()
        );
    };

    if (sheets.size() <= 1u) {
        keel::xls::SheetGrid empty{};
        registerSheet({}, target.displayName.as_ref(), sheets.empty() ? empty : sheets[0]);
        return;
    }

    keel::Array<InspectChildItem> children{};
    for (keel::usize i = 0u; i < sheets.size(); ++i) {
        keel::String sname = keel::format("Sheet{}", i + 1u);
        InspectStep st{};
        st.kind = InspectStepKind::Child;
        st.name = sname.clone();
        InspectChildItem item{};
        item.name = sname.clone();
        item.step = st.Clone();
        item.kind = InspectNodeKind::Table;
        item.dtype = InspectDType::Table;
        item.typeLabel = keel::String::from("worksheet");
        item.dimsLabel = keel::format("{}x{}", sheets[i].rows, sheets[i].cols);
        item.preview = keel::String::from("Spreadsheet table");
        children.push_back(keel::move(item));

        InspectStep pathArr[1] = {st.Clone()};
        registerSheet(keel::ArrayRef<InspectStep>(pathArr, 1u), sname.as_ref(), sheets[i]);
    }
    target.memStore.PutContainer(
        target.cacheKey.as_ref(),
        {},
        target.displayName.as_ref(),
        "WORKBOOK",
        children.as_ref()
    );
}
#endif

} // namespace

bool OpenCsvTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
#if defined(GUIKIT_INSPECTOR_HAS_CSV)
    if (!OpenTextOrMarkdownTarget(target, false, virtualReader)) {
        return false;
    }
    if (!EnsureAllTargetBytes(target, virtualReader)) {
        return false;
    }
    auto utf8Res = keel::decode_text_to_utf8_auto(target.inMemoryBytes.as_ref(), &target.textEnc, true);
    keel::String fallback{};
    keel::StringRef textView{};
    if (utf8Res) {
        textView = utf8Res.value().as_ref();
    } else {
        textView = keel::StringRef(
            reinterpret_cast<const char*>(target.inMemoryBytes.data()),
            target.inMemoryBytes.size()
        );
    }

    keel::csv::GridReadOptions gopts{};
    if (LowerExtension(target.displayName.as_ref()) == "tsv") {
        gopts.delimiter = '\t';
    }
    keel::csv::Grid grid = keel::csv::read_grid(textView, gopts);
    PopulateTableFromCsvGrid(target, grid);
    target.usesMemStore = true;
    target.ok = true;
    return true;
#else
    return OpenTextOrMarkdownTarget(target, false, virtualReader);
#endif
}

bool OpenXlsTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
#if defined(GUIKIT_INSPECTOR_HAS_XLS)
    if (!EnsureAllTargetBytes(target, virtualReader)) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to read workbook");
        return false;
    }
    PopulateWorkbookIntoMemStore(target);
    target.usesMemStore = true;
    target.ok = true;
    return true;
#else
    keel::discard(virtualReader);
    target.ok = false;
    target.errorMsg = keel::String::from("XLS/XLSX support not compiled in");
    return false;
#endif
}

} // namespace guikit::inspector::detail
