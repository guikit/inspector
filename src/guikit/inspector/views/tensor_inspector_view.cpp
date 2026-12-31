#include "guikit/inspector/views/tensor_inspector_view.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/number.h"

namespace guikit::inspector {

namespace {

Color ComputeHeatmapBg(keel::f64 val, keel::f64 minVal, keel::f64 maxVal, bool darkTheme) noexcept {
    if (!keel::is_finite(val) || !keel::is_finite(minVal) || !keel::is_finite(maxVal)) {
        return Color::Transparent();
    }
    const keel::f64 span = maxVal - minVal;
    const keel::f64 t = (span > 1.0e-15)
        ? keel::clamp((val - minVal) / span, 0.0, 1.0)
        : 0.5;
    // Diverging cool blue -> neutral -> warm coral/amber tint with subtle alpha so text stays crisp
    const keel::u8 alpha = darkTheme ? 76u : 58u;
    if (t < 0.5) {
        const keel::f64 u = (0.5 - t) * 2.0;
        const keel::u8 a = keel::as<keel::u8>(keel::as<keel::f64>(alpha) * u);
        return Color{45u, 125u, 235u, a};
    }
    const keel::f64 u = (t - 0.5) * 2.0;
    const keel::u8 a = keel::as<keel::u8>(keel::as<keel::f64>(alpha) * u);
    return Color{235u, 105u, 55u, a};
}

} // namespace

void TensorInspectorView::ResetForTarget() noexcept {
    m_grid.Reset();
    m_slice = InspectSliceSpec{};
    m_tiles.clear();
    m_stats = InspectTensorStats{};
    m_statsSliceHash = 0xFFFFFFFFFFFFFFFFULL;
    m_statsGen = 0u;
    m_editError.clear();
}

void TensorInspectorView::SwapAxes() noexcept {
    const keel::u32 tmp = m_slice.rowDim;
    m_slice.rowDim = m_slice.colDim;
    m_slice.colDim = tmp;
    m_grid.ResetColumnState(true);
    m_grid.ClearSelection();
}

void TensorInspectorView::RenderToolbarControls(
    ToolbarScope& tb,
    Context& ui,
    const InspectTensorMeta& meta
) {
    keel::discard(ui);
    if (!meta.isTable && InspectDTypeIsNumeric(meta.dtype)) {
        tb.Option(m_numberFormat, InspectNumberFormat::Compact, {
            .text = "Compact",
            .tooltip = "General compact numeric notation"
        });
        tb.Option(m_numberFormat, InspectNumberFormat::Fixed, {
            .text = "Fixed",
            .tooltip = "Fixed decimal places"
        });
        tb.Option(m_numberFormat, InspectNumberFormat::Scientific, {
            .text = "Sci",
            .tooltip = "Scientific exponential notation"
        });

        if (tb.Action({
                .icon = Icon::Minus(),
                .square = true,
                .tooltip = "Decrease decimal precision",
                .disabled = m_precision <= 1
            }).clicked) {
            if (m_precision > 1) --m_precision;
        }
        tb.Label(ui.Format(".{}", m_precision), false);
        if (tb.Action({
                .icon = Icon::Plus(),
                .square = true,
                .tooltip = "Increase decimal precision",
                .disabled = m_precision >= 12
            }).clicked) {
            if (m_precision < 12) ++m_precision;
        }
        tb.Separator();
        tb.Toggle(m_heatmap, {
            .text = "Heatmap",
            .icon = Icon::Heatmap(),
            .tooltip = "Color numeric cells by min..max range"
        });
    }

    if (tb.Action({
            .text = "Transpose",
            .icon = Icon::Swap(),
            .tooltip = "Swap displayed row and column axes"
        }).clicked) {
        SwapAxes();
    }
}

void TensorInspectorView::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTensorMeta& meta,
    bool showInternalToolbar,
    DrillCellCallback onDrillCell
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
    } else if (m_syncedGen != gen) {
        m_tiles.clear();
        m_statsGen = 0u;
        m_syncedGen = gen;
    }

    m_slice.NormalizeForDims(meta.dims.as_ref());
    const keel::u64 sliceHash = m_slice.HashKey();
    const keel::u64 totalRows = meta.RowsForAxes(m_slice.rowDim);
    const keel::u64 totalCols = meta.ColsForAxes(m_slice.colDim);

    bool anyPending = false;
    if (!meta.isTable && InspectDTypeIsNumeric(meta.dtype)) {
        if (m_statsSliceHash != sliceHash || m_statsGen != gen) {
            InspectTensorStats st{};
            bool pending = false;
            if (source.QueryTensorStats(rootUri, path, m_slice, st, pending)) {
                m_stats = st;
                m_statsSliceHash = sliceHash;
                m_statsGen = gen;
            } else if (pending) {
                anyPending = true;
            }
        }
    }

    auto fetchCachedTile = [&](keel::u64 tileRow, keel::u64 tileCol) -> const InspectTensorTile* {
        for (keel::usize i = 0u; i < m_tiles.size(); ++i) {
            if (m_tiles[i].tileRow == tileRow &&
                m_tiles[i].tileCol == tileCol &&
                m_tiles[i].sliceHash == sliceHash &&
                m_tiles[i].generation == gen) {
                return &m_tiles[i].data;
            }
        }
        InspectTensorTile tile{};
        bool pending = false;
        if (source.QueryTensorTile(
                rootUri,
                path,
                m_slice,
                tileRow * kTileRows,
                tileCol * kTileCols,
                kTileRows,
                kTileCols,
                tile,
                pending
            )) {
            if (m_tiles.size() >= kMaxCachedTiles) {
                m_tiles.erase(0u);
            }
            CachedTile entry{};
            entry.tileRow = tileRow;
            entry.tileCol = tileCol;
            entry.sliceHash = sliceHash;
            entry.generation = gen;
            entry.data = keel::move(tile);
            m_tiles.push_back(keel::move(entry));
            return &m_tiles.back().data;
        }
        if (pending) {
            anyPending = true;
        }
        return nullptr;
    };

    auto formatCellString = [&](keel::u64 r, keel::u64 c, keel::f64& outNumeric, bool& outHasNum) -> keel::String {
        outNumeric = 0.0;
        outHasNum = false;
        const keel::u64 tr = r / kTileRows;
        const keel::u64 tc = c / kTileCols;
        const InspectTensorTile* tile = fetchCachedTile(tr, tc);
        if (!tile) {
            return keel::String::from("...");
        }
        const keel::u64 lr = r - tile->startRow;
        const keel::u64 lc = c - tile->startCol;
        if (lr >= tile->rowCount || lc >= tile->colCount) {
            return {};
        }
        const keel::usize idx = keel::as<keel::usize>(lr) * tile->colCount + keel::as<keel::usize>(lc);
        if (tile->hasStrings) {
            return idx < tile->stringValues.size() ? tile->stringValues[idx].clone() : keel::String{};
        }
        if (idx >= tile->realValues.size()) {
            return {};
        }
        const keel::f64 re = tile->realValues[idx];
        outNumeric = re;
        outHasNum = true;
        if (meta.dtype == InspectDType::Logical) {
            return keel::String::from(re != 0.0 ? "true" : "false");
        }
        keel::String reStr = FormatInspectNumber(re, m_numberFormat, m_precision);
        if (tile->isComplex && idx < tile->imagValues.size()) {
            const keel::f64 im = tile->imagValues[idx];
            const keel::String imStr = FormatInspectNumber(keel::abs(im), m_numberFormat, m_precision);
            return keel::format("{} {} {}i", reStr.as_ref(), im < 0.0 ? "-" : "+", imStr.as_ref());
        }
        return reStr;
    };

    auto copySelectionCsv = [&]() {
        if (totalRows == 0u || totalCols == 0u) return;
        keel::u64 r0 = 0u;
        keel::u64 c0 = 0u;
        keel::u64 r1 = totalRows > 64u ? 63u : (totalRows - 1u);
        keel::u64 c1 = totalCols > 32u ? 31u : (totalCols - 1u);
        if (m_grid.HasSelection()) {
            const keel::u64 ar = m_grid.AnchorRow();
            const keel::u64 br = m_grid.ActiveRow();
            const keel::u64 ac = m_grid.AnchorCol();
            const keel::u64 bc = m_grid.ActiveCol();
            r0 = ar < br ? ar : br;
            r1 = ar > br ? ar : br;
            c0 = ac < bc ? ac : bc;
            c1 = ac > bc ? ac : bc;
        }
        if (r1 >= totalRows) r1 = totalRows - 1u;
        if (c1 >= totalCols) c1 = totalCols - 1u;
        if ((r1 - r0 + 1u) * (c1 - c0 + 1u) > 8192u) {
            r1 = r0 + 127u < totalRows ? (r0 + 127u) : (totalRows - 1u);
            c1 = c0 + 63u < totalCols ? (c0 + 63u) : (totalCols - 1u);
        }
        keel::String csv{};
        for (keel::u64 r = r0; r <= r1; ++r) {
            if (r > r0) csv.push_back('\n');
            for (keel::u64 c = c0; c <= c1; ++c) {
                if (c > c0) csv.push_back(',');
                keel::f64 dummy = 0.0;
                bool dummyHas = false;
                keel::String s = formatCellString(r, c, dummy, dummyHas);
                csv.append(s.as_ref());
            }
        }
        ui.SetClipboardText(csv.as_ref());
    };

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar) {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        RenderToolbarControls(tb, ui, meta);
        tb.Spacer();
        if (tb.Action({
                .text = "Copy CSV",
                .icon = Icon::Copy(),
                .tooltip = "Copy selected cells (or visible block) as CSV"
            }).clicked) {
            copySelectionCsv();
        }
    }

    // N-D Axis Slice Selector Strip (for 3D+ tensors)
    if (meta.dims.size() >= 3u) {
        auto sliceBar = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 5.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(sliceBar);

        Text(ui, ui.Format("Axes: Dim {} x Dim {}", m_slice.rowDim + 1u, m_slice.colDim + 1u), {
            .role = TextRole::LabelSmall,
            .variant = UiVariant::Muted
        });

        for (keel::usize d = 0u; d < meta.dims.size(); ++d) {
            if (d == keel::as<keel::usize>(m_slice.rowDim) ||
                d == keel::as<keel::usize>(m_slice.colDim)) {
                continue;
            }
            auto scope = ui.IdScope(keel::as<keel::u64>(d));
            keel::discard(scope);
            const keel::u64 maxDim = meta.dims[d] > 0u ? meta.dims[d] : 1u;
            keel::i64 idx1Based = keel::as<keel::i64>(m_slice.fixedIndices[d] + 1u);
            if (SpinBox(ui, idx1Based, {
                    .prefix = ui.Format("D{}:", d + 1u),
                    .suffix = ui.Format("/{}", maxDim),
                    .min = 1.0,
                    .max = keel::as<keel::f64>(maxDim),
                    .step = 1.0,
                    .size = UiSize::Sm,
                    .width = AxisSize::Fixed(136.0f)
                }).changed) {
                const keel::i64 clamped = idx1Based < 1
                    ? 1
                    : (idx1Based > keel::as<keel::i64>(maxDim) ? keel::as<keel::i64>(maxDim) : idx1Based);
                m_slice.fixedIndices[d] = keel::as<keel::u64>(clamped - 1);
            }
        }
    }

    // Summary Statistics Bar
    if (!meta.isTable && m_showStats && m_stats.valid && m_stats.finiteCount > 0u) {
        auto statsBar = Row(ui, {
            .gap = 16.0f,
            .padding = Padding::Symmetric(10.0f, 4.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(statsBar);
        Text(ui, ui.Format("Min: {}", FormatInspectNumber(m_stats.minVal, m_numberFormat, m_precision).as_ref()), {
            .role = TextRole::CodeSmall, .variant = UiVariant::Muted
        });
        Text(ui, ui.Format("Max: {}", FormatInspectNumber(m_stats.maxVal, m_numberFormat, m_precision).as_ref()), {
            .role = TextRole::CodeSmall, .variant = UiVariant::Muted
        });
        Text(ui, ui.Format("Mean: {}", FormatInspectNumber(m_stats.meanVal, m_numberFormat, m_precision).as_ref()), {
            .role = TextRole::CodeSmall, .variant = UiVariant::Muted
        });
        Text(ui, ui.Format("Std: {}", FormatInspectNumber(m_stats.stdVal, m_numberFormat, m_precision).as_ref()), {
            .role = TextRole::CodeSmall, .variant = UiVariant::Muted
        });
        if (m_stats.nanCount > 0u) {
            Text(ui, ui.Format("NaNs: {}", m_stats.nanCount), {
                .role = TextRole::CodeSmall, .variant = UiVariant::Warning
            });
        }
    }

    if (!m_editError.empty()) {
        auto errRow = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 4.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(errRow);
        Text(ui, m_editError.as_ref(), {.role = TextRole::LabelSmall, .variant = UiVariant::Danger});
    }

    const bool dark = ui.IsDarkMode();
    const keel::f32 charPx = DataGrid::MeasureMonoCharPx(ui.GetCanvas(), 7.4f);
    const keel::f32 defaultColW = keel::clamp(
        keel::as<keel::f32>(m_colWidthChars) * charPx + 20.0f,
        64.0f,
        320.0f
    );
    const keel::String corner = keel::format("{}x{}", totalRows, totalCols);

    DataGridOptions gridOpts{};
    gridOpts.rowCount = totalRows;
    gridOpts.colCount = totalCols;
    gridOpts.twoLineColHeader = meta.isTable;
    gridOpts.defaultColWidth = meta.isTable ? 128.0f : defaultColW;
    gridOpts.cornerText = corner.as_ref();
    gridOpts.emptyText = anyPending ? "Loading slice..." : "Empty array (0 elements)";
    gridOpts.renderOuterBorder = false;
    gridOpts.readOnly = meta.readOnly;
    gridOpts.contentEpochHash = (gen << 32u) ^ (sliceHash & 0xFFFFFFFFULL);
    gridOpts.completedDataToken = m_tiles.size();
    gridOpts.width = SizeMode::Stretch;
    gridOpts.height = SizeMode::Stretch;

    gridOpts.formatColHeader = [&](keel::u64 col, keel::Arena& arena) -> DataGridColHeader {
        DataGridColHeader hdr{};
        if (meta.isTable && m_slice.rowDim == 0u && keel::as<keel::usize>(col) < meta.tableColumns.size()) {
            const auto& tc = meta.tableColumns[keel::as<keel::usize>(col)];
            hdr.title = keel::format_arena(arena, "{}", tc.name.as_ref());
            if (!tc.typeLabel.empty()) {
                hdr.subtitle = keel::format_arena(arena, "{}", tc.typeLabel.as_ref());
            }
            hdr.titleAlign = Alignment::Start;
        } else {
            hdr.title = keel::format_arena(arena, "{}", col + 1u);
            hdr.titleAlign = Alignment::End;
        }
        return hdr;
    };

    gridOpts.formatRowHeader = [&](keel::u64 row, keel::u64 firstVisCol, keel::Arena& arena) -> DataGridRowHeader {
        keel::discard(firstVisCol);
        DataGridRowHeader rh{};
        rh.label = keel::format_arena(arena, "{}", row + 1u);
        return rh;
    };

    gridOpts.queryCell = [&](keel::u64 row, keel::u64 col, keel::Arena& arena) -> DataGridCellView {
        DataGridCellView cv{};
        const keel::u64 tr = row / kTileRows;
        const keel::u64 tc = col / kTileCols;
        const InspectTensorTile* tile = fetchCachedTile(tr, tc);
        if (!tile) {
            cv.loaded = false;
            cv.text = "...";
            return cv;
        }
        keel::f64 numVal = 0.0;
        bool hasNum = false;
        const keel::String s = formatCellString(row, col, numVal, hasNum);
        cv.loaded = true;
        cv.text = keel::format_arena(arena, "{}", s.as_ref());
        cv.align = (meta.isTable && !hasNum) ? Alignment::Start : Alignment::End;
        cv.fontStyle = meta.isTable ? FontStyle::Regular : FontStyle::Monospace;
        if (m_heatmap && hasNum && m_stats.valid) {
            cv.bgColor = ComputeHeatmapBg(numVal, m_stats.minVal, m_stats.maxVal, dark);
        }
        return cv;
    };

    gridOpts.onCopyRequested = copySelectionCsv;

    if (onDrillCell) {
        gridOpts.onActivateCell = [&](keel::u64 r, keel::u64 c) {
            onDrillCell(r, c);
        };
    }

    if (!meta.readOnly) {
        gridOpts.onCommitCellEdit = [&](keel::u64 r, keel::u64 c, keel::StringRef newText) {
            keel::String err{};
            if (source.CommitTensorCell(rootUri, path, m_slice, r, c, newText, err)) {
                m_editError.clear();
                m_tiles.clear();
                m_statsGen = 0u;
            } else {
                m_editError = keel::move(err);
            }
        };
    }

    m_grid.Render(ui, gridOpts);

    if (anyPending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
