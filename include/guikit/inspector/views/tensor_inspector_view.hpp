#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/data_grid.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Standalone virtualized 2D/N-D Tensor & Table Grid Inspector widget (`O(visible cells)` per frame).
/// Supports arbitrary N-D slice selection, axis transpose, Fixed/Scientific/Compact formatting,
/// heatmap coloring, summary statistics strip, CSV clipboard copy, and optional inline cell editing.
class TensorInspectorView {
public:
    using DrillCellCallback = keel::Function<void(keel::u64 row, keel::u64 col)>;

    TensorInspectorView() = default;
    ~TensorInspectorView() noexcept = default;

    TensorInspectorView(const TensorInspectorView&) = delete;
    TensorInspectorView& operator=(const TensorInspectorView&) = delete;

    void ResetForTarget() noexcept;

    /// Emits format, precision, heatmap, transpose, column-width, and Copy CSV controls into `tb`.
    void RenderToolbarControls(
        ToolbarScope& tb,
        Context& ui,
        const InspectTensorMeta& meta
    );

    /// Renders optional N-D axis slice strip, stats strip, virtualized `guikit::DataGrid`, and status bar.
    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTensorMeta& meta,
        bool showInternalToolbar = false,
        DrillCellCallback onDrillCell = {}
    );

    [[nodiscard]] bool Heatmap() const noexcept { return m_heatmap; }
    void SetHeatmap(bool enabled) noexcept { m_heatmap = enabled; }

    [[nodiscard]] InspectNumberFormat NumberFormat() const noexcept { return m_numberFormat; }
    void SetNumberFormat(InspectNumberFormat fmt) noexcept { m_numberFormat = fmt; }

    [[nodiscard]] keel::i32 Precision() const noexcept { return m_precision; }
    void SetPrecision(keel::i32 prec) noexcept { m_precision = prec; }

    [[nodiscard]] const InspectSliceSpec& SliceSpec() const noexcept { return m_slice; }
    void SwapAxes() noexcept;

private:
    struct CachedTile {
        keel::u64 tileRow = 0u;
        keel::u64 tileCol = 0u;
        keel::u64 sliceHash = 0u;
        keel::u64 generation = 0u;
        InspectTensorTile data{};
    };

    static constexpr keel::u32 kTileRows = 128u;
    static constexpr keel::u32 kTileCols = 32u;
    static constexpr keel::usize kMaxCachedTiles = 24u;

    DataGrid m_grid{};
    InspectSliceSpec m_slice{};
    InspectNumberFormat m_numberFormat = InspectNumberFormat::Compact;
    keel::i32 m_precision = 4;
    keel::i32 m_colWidthChars = 13;
    bool m_heatmap = false;
    bool m_showStats = true;

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::Array<CachedTile> m_tiles{};
    InspectTensorStats m_stats{};
    keel::u64 m_statsSliceHash = 0xFFFFFFFFFFFFFFFFULL;
    keel::u64 m_statsGen = 0u;
    keel::String m_editError{};
};

} // namespace guikit::inspector
