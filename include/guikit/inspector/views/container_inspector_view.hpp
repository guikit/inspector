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

/// Active tab when a container carries both child items and metadata attributes/tags.
enum class ContainerInspectorTab : keel::u8 {
    Items      = 0u,
    Attributes = 1u
};

/// Standalone hierarchical Container & Metadata/Tags Inspector widget.
/// Renders sortable, filterable child items (`.mat` variables/fields/cells, `.h5` groups/datasets,
/// `.xlsx` sheets) alongside node attributes / headers / DICOM `(gggg,eeee)` tags.
class ContainerInspectorView {
public:
    using DrillCallback = keel::Function<void(const InspectStep& step)>;

    ContainerInspectorView() = default;
    ~ContainerInspectorView() noexcept = default;

    ContainerInspectorView(const ContainerInspectorView&) = delete;
    ContainerInspectorView& operator=(const ContainerInspectorView&) = delete;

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

private:
    ContainerInspectorTab m_tab = ContainerInspectorTab::Items;
    keel::String m_filterQuery{};
    keel::i32 m_selectedItemRow = -1;
    keel::i32 m_selectedAttrRow = -1;
    keel::i32 m_sortCol = 0;
    TableSortDirection m_sortDir = TableSortDirection::Ascending;
};

} // namespace guikit::inspector
