#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/table.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Active tab when a container carries both child nodes and metadata attributes/tags.
enum class ContainerInspectorTab : keel::u8 {
    Nodes      = 0u,
    Items      = 0u,
    Meta       = 1u,
    Attributes = 1u
};

/// Standalone hierarchical Container & Metadata/Tags Inspector widget.
/// Renders sortable, filterable child items (`.zip`/`.tar`/`.7z` entries, `.json`/`.xml` nodes,
/// `.mat` variables/fields/cells, `.h5` groups/datasets, `.xlsx` sheets) alongside node attributes / tags.
class ContainerInspector {
public:
    using DrillCallback = keel::Function<void(const InspectStep& step)>;

    ContainerInspector() = default;
    ~ContainerInspector() noexcept = default;

    ContainerInspector(const ContainerInspector&) = delete;
    ContainerInspector& operator=(const ContainerInspector&) = delete;

    void ResetForTarget() noexcept;

    void RenderToolbarControls(
        ToolbarScope& tb,
        const InspectNodeSnapshot& snapshot
    );

    void Render(
        Context& ui,
        const InspectNodeSnapshot& snapshot,
        DrillCallback onDrill = {},
        bool showInternalToolbar = false
    );

    [[nodiscard]] ContainerInspectorTab ActiveTab() const noexcept { return m_tab; }
    void SetActiveTab(ContainerInspectorTab tab) noexcept { m_tab = tab; }

    void OpenFind() noexcept {
        m_filterOpen = true;
        m_pendingFilterFocus = true;
    }
    [[nodiscard]] bool IsFindOpen() const noexcept { return m_filterOpen; }

private:
    ContainerInspectorTab m_tab = ContainerInspectorTab::Items;
    bool m_filterOpen = false;
    bool m_pendingFilterFocus = false;
    keel::String m_filterQuery{};
    keel::i32 m_selectedItemRow = -1;
    keel::i32 m_selectedAttrRow = -1;
    keel::i32 m_sortCol = 0;
    TableSortDirection m_sortDir = TableSortDirection::Ascending;
};

} // namespace guikit::inspector
