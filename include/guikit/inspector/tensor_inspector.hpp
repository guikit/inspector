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
class TensorInspector {
public:
    using DrillCellCallback = keel::Function<void(const InspectStep& cellStep)>;

    TensorInspector() = default;
    ~TensorInspector() noexcept = default;

    TensorInspector(const TensorInspector&) = delete;
    TensorInspector& operator=(const TensorInspector&) = delete;

    void ResetForTarget() noexcept;

    /// Maps `(viewRow, viewCol)` through the current slice/transpose state into a canonical N-D `InspectStepKind::Cell`.
    void BuildDrillCellStep(
        const InspectTensorMeta& meta,
        keel::u64 viewRow,
        keel::u64 viewCol,
        InspectStep& outStep
    ) const;

    void RenderToolbarControls(
        ToolbarScope& tb,
        Context& ui,
        const InspectTensorMeta& meta
    );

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

    [[nodiscard]] bool ShowStats() const noexcept { return m_showStats; }
    void SetShowStats(bool enabled) noexcept { m_showStats = enabled; }

    [[nodiscard]] InspectNumberFormat NumberFormat() const noexcept { return m_numberFormat; }
    void SetNumberFormat(InspectNumberFormat fmt) noexcept { m_numberFormat = fmt; }

    [[nodiscard]] keel::i32 Precision() const noexcept { return m_precision; }
    void SetPrecision(keel::i32 prec) noexcept { m_precision = prec; }

    [[nodiscard]] const InspectSliceSpec& SliceSpec() const noexcept { return m_slice; }
    void SwapAxes() noexcept;

    [[nodiscard]] const DataGrid& Grid() const noexcept { return m_grid; }
    void OpenFind() noexcept {
        m_searchOpen = true;
        m_pendingFindFocus = true;
    }
    [[nodiscard]] bool IsSearchOpen() const noexcept { return m_searchOpen; }
    [[nodiscard]] bool IsSearching() const noexcept { return m_activeSearch.active; }

private:
    struct CachedTile {
        keel::u64 tileRow = 0u;
        keel::u64 tileCol = 0u;
        keel::u64 sliceHash = 0u;
        keel::u64 generation = 0u;
        InspectTensorTile data{};
    };

    struct ActiveCellSearch {
        bool active = false;
        bool forward = true;
        keel::u64 originFlat = 0u;
        keel::u64 stepCursor = 1u;
        keel::u64 stepLimit = 0u;
        keel::u64 totalCells = 0u;
        keel::u64 sliceHash = 0u;
    };

    static constexpr keel::u32 kTileRows = 128u;
    static constexpr keel::u32 kTileCols = 32u;
    static constexpr keel::usize kMaxCachedTiles = 24u;
    static constexpr keel::u64 kMaxSearchCells = 4ULL * 1024ULL * 1024ULL;
    static constexpr keel::u32 kSearchCellsPerFrame = 16384u;

    DataGrid m_grid{};
    InspectSliceSpec m_slice{};
    InspectNumberFormat m_numberFormat = InspectNumberFormat::Compact;
    keel::i32 m_precision = 4;
    keel::i32 m_colWidthChars = 13;
    bool m_heatmap = false;
    bool m_showStats = true;

    bool m_searchOpen = false;
    bool m_pendingFindFocus = false;
    bool m_searchMatchCase = false;
    bool m_searchMissed = false;
    bool m_searchMatched = false;
    ActiveCellSearch m_activeSearch{};
    keel::String m_searchInput{};

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::Array<CachedTile> m_tiles{};
    InspectTensorStats m_stats{};
    keel::u64 m_statsSliceHash = 0xFFFFFFFFFFFFFFFFULL;
    keel::u64 m_statsGen = 0u;
    keel::String m_editError{};
};

} // namespace guikit::inspector
