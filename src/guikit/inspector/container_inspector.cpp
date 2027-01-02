#include "guikit/inspector/container_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"

namespace guikit::inspector {

namespace {

char ToLowerAscii(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? keel::as<char>(c - 'A' + 'a') : c;
}

bool ContainsCaseInsensitive(keel::StringRef haystack, keel::StringRef needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    const keel::usize limit = haystack.size() - needle.size();
    for (keel::usize i = 0u; i <= limit; ++i) {
        bool match = true;
        for (keel::usize j = 0u; j < needle.size(); ++j) {
            if (ToLowerAscii(haystack[i + j]) != ToLowerAscii(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

keel::i32 CompareAsciiCaseInsensitive(keel::StringRef a, keel::StringRef b) noexcept {
    const keel::usize n = a.size() < b.size() ? a.size() : b.size();
    for (keel::usize i = 0u; i < n; ++i) {
        const char ca = ToLowerAscii(a[i]);
        const char cb = ToLowerAscii(b[i]);
        if (ca < cb) return -1;
        if (ca > cb) return 1;
    }
    if (a.size() < b.size()) return -1;
    if (a.size() > b.size()) return 1;
    return 0;
}

} // namespace

void ContainerInspector::ResetForTarget() noexcept {
    m_selectedItemRow = -1;
    m_selectedAttrRow = -1;
    m_pendingFilterFocus = false;
    m_filterQuery.clear();
}

void ContainerInspector::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectNodeSnapshot& snapshot
) {
    const bool hasNodes = !snapshot.children.empty();
    const bool hasMeta = !snapshot.attributes.empty();
    if (hasNodes && hasMeta) {
        tb.Option(m_tab, ContainerInspectorTab::Nodes, {
            .text = "Nodes",
            .icon = Icon::Folder()
        });
        tb.Option(m_tab, ContainerInspectorTab::Meta, {
            .text = "Meta",
            .icon = Icon::Info()
        });
    }
}

void ContainerInspector::Render(
    Context& ui,
    const InspectNodeSnapshot& snapshot,
    DrillCallback onDrill,
    bool showInternalToolbar
) {
    const bool hasNodes = !snapshot.children.empty();
    const bool hasMeta = !snapshot.attributes.empty();
    ContainerInspectorTab effTab = m_tab;
    if (effTab == ContainerInspectorTab::Nodes && !hasNodes && hasMeta) {
        effTab = ContainerInspectorTab::Meta;
    } else if (effTab == ContainerInspectorTab::Meta && !hasMeta && hasNodes) {
        effTab = ContainerInspectorTab::Nodes;
    }

    const FindBarMode effFindMode = ResolveFindBarMode(FindBarMode::Auto, ui.GetZone());
    const FindBarPosition effFindPos = ResolveFindBarPosition(FindBarPosition::Auto, ui.GetZone());
    const bool persistentFind = (effFindMode == FindBarMode::PersistentBar);
    const bool isOverlayMode = (effFindMode == FindBarMode::Overlay);
    const bool isBottomBar = !isOverlayMode && IsFindBarBottom(effFindPos);
    if (persistentFind) {
        m_filterOpen = true;
    }
    if (ui.ConsumeAction(KeyAction::Find)) {
        m_filterOpen = true;
        m_pendingFilterFocus = true;
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar && hasNodes && hasMeta) {
        auto topBar = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 6.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(topBar);

        constexpr keel::StringRef kTabLabels[2] = {"Nodes", "Meta"};
        keel::i32 activeIdx = (effTab == ContainerInspectorTab::Meta) ? 1 : 0;
        if (Select(
                ui,
                activeIdx,
                keel::ArrayRef<keel::StringRef>(kTabLabels, 2u),
                SelectOptions{
                    .size = UiSize::Sm,
                    .width = AxisSize::Fixed(104.0f)
                }
            ).changed) {
            m_tab = (activeIdx == 1) ? ContainerInspectorTab::Meta : ContainerInspectorTab::Nodes;
            effTab = m_tab;
        }
    }

    auto countFiltered = [&](keel::StringRef q, keel::usize& outTotal) -> keel::usize {
        if (effTab == ContainerInspectorTab::Items) {
            outTotal = snapshot.children.size();
            if (q.empty()) return outTotal;
            keel::usize n = 0u;
            for (keel::usize i = 0u; i < snapshot.children.size(); ++i) {
                const auto& it = snapshot.children[i];
                if (ContainsCaseInsensitive(it.name.as_ref(), q) ||
                    ContainsCaseInsensitive(it.typeLabel.as_ref(), q) ||
                    ContainsCaseInsensitive(it.preview.as_ref(), q)) {
                    ++n;
                }
            }
            return n;
        }
        outTotal = snapshot.attributes.size();
        if (q.empty()) return outTotal;
        keel::usize n = 0u;
        for (keel::usize i = 0u; i < snapshot.attributes.size(); ++i) {
            const auto& attr = snapshot.attributes[i];
            if (ContainsCaseInsensitive(attr.key.as_ref(), q) ||
                ContainsCaseInsensitive(attr.tagText.as_ref(), q) ||
                ContainsCaseInsensitive(attr.valueText.as_ref(), q)) {
                ++n;
            }
        }
        return n;
    };

    auto renderFilterBar = [&]() {
        if (!m_filterOpen) {
            return;
        }
        const bool reqFocus = m_pendingFilterFocus;
        m_pendingFilterFocus = false;

        auto evalStatus = [&](bool /*qChanged*/, keel::i32 /*clickedToggle*/) -> FindBarStatus {
            const keel::StringRef q = m_filterQuery.as_ref().trim();
            keel::usize totalN = 0u;
            const keel::usize matchN = countFiltered(q, totalN);
            const UiVariant v = (!q.empty() && matchN == 0u) ? UiVariant::Danger : UiVariant::Secondary;
            return FindBarStatus{
                .text = ui.Format("{}/{}", matchN, totalN),
                .variant = v
            };
        };

        const FindBarResult fb = FindBar(ui, m_filterQuery, {
            .mode = effFindMode,
            .position = effFindPos,
            .inFlowContainer = !isOverlayMode,
            .showNavButtons = false,
            .stretchInputInBar = true,
            .placeholder = effTab == ContainerInspectorTab::Nodes
                ? "Filter nodes by name, type, or preview..."
                : "Filter metadata / tags...",
            .evaluateStatus = evalStatus,
            .statusWidthDp = 64.0f,
            .requestFocus = reqFocus,
            .hostMargin = Padding(8.0f, 34.0f, 16.0f, 8.0f),
            .size = UiSize::Sm
        });

        if (persistentFind) {
            if (fb.blurRequested) {
                ui.RequestFocus(Id::Null());
            }
        } else if (fb.closeRequested || ui.ConsumeAction(KeyAction::Cancel)) {
            m_filterOpen = false;
            m_filterQuery.clear();
            FindBarResult fbMut = fb;
            fbMut.DetachFromParent();
            ui.RequestFocus(Id::Null());
            ui.RequestRepaint(2);
        }
    };

    auto tableHost = Box(ui, {
        .direction = FlexDirection::Column,
        .gap = 0.0f,
        .width = SizeMode::Stretch,
        .height = SizeMode::Stretch,
        .clipChildren = true
    });
    keel::discard(tableHost);

    if (!isOverlayMode && !isBottomBar) {
        renderFilterBar();
    }

    const keel::StringRef query = m_filterOpen ? m_filterQuery.as_ref().trim() : keel::StringRef{};

    if (effTab == ContainerInspectorTab::Items) {
        keel::Array<keel::usize> indices{};
        indices.reserve(snapshot.children.size());
        for (keel::usize i = 0u; i < snapshot.children.size(); ++i) {
            const auto& it = snapshot.children[i];
            if (query.empty() ||
                ContainsCaseInsensitive(it.name.as_ref(), query) ||
                ContainsCaseInsensitive(it.typeLabel.as_ref(), query) ||
                ContainsCaseInsensitive(it.preview.as_ref(), query)) {
                indices.push_back(i);
            }
        }

        if (m_sortDir != TableSortDirection::None && indices.size() > 1u) {
            const keel::i32 sign = (m_sortDir == TableSortDirection::Ascending) ? 1 : -1;
            for (keel::usize gap = indices.size() / 2u; gap > 0u; gap /= 2u) {
                for (keel::usize i = gap; i < indices.size(); ++i) {
                    const keel::usize temp = indices[i];
                    keel::usize j = i;
                    while (j >= gap) {
                        const auto& a = snapshot.children[indices[j - gap]];
                        const auto& b = snapshot.children[temp];
                        keel::i32 cmp = 0;
                        if (m_sortCol == 1) {
                            cmp = CompareAsciiCaseInsensitive(a.typeLabel.as_ref(), b.typeLabel.as_ref());
                        } else if (m_sortCol == 3) {
                            cmp = (a.byteSize < b.byteSize) ? -1 : (a.byteSize > b.byteSize ? 1 : 0);
                        } else {
                            cmp = CompareAsciiCaseInsensitive(a.name.as_ref(), b.name.as_ref());
                        }
                        if (cmp * sign <= 0) {
                            break;
                        }
                        indices[j] = indices[j - gap];
                        j -= gap;
                    }
                    indices[j] = temp;
                }
            }
        }

        TableColumn cols[5] = {
            {.title = "Name",       .flex = 1.6f, .minWidth = 120.0f, .sortable = true},
            {.title = "Type",       .width = 116.0f, .minWidth = 72.0f, .sortable = true},
            {.title = "Dimensions", .width = 118.0f, .minWidth = 76.0f, .align = Alignment::End},
            {.title = "Size",       .width = 96.0f,  .minWidth = 68.0f, .align = Alignment::End, .sortable = true},
            {.title = "Preview",    .flex = 2.0f, .minWidth = 140.0f}
        };

        {
            auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 5u), {
                .totalRows = indices.size(),
                .selectedRow = m_selectedItemRow,
                .sortColumn = m_sortCol,
                .sortDirection = m_sortDir,
                .emptyText = "No matching nodes",
                .size = UiSize::Sm,
                .width = SizeMode::Stretch,
                .height = SizeMode::Stretch,
                .border = {.width = 0.0f}
            });

            while (auto row = tbl.NextRow()) {
                const auto& item = snapshot.children[indices[row.Index()]];
                tbl.TextCell(item.name.as_ref());
                tbl.TextCell(item.typeLabel.as_ref());
                tbl.TextCell(item.dimsLabel.as_ref());
                if (item.byteSize == 0u) {
                    tbl.TextCell("-");
                } else {
                    const keel::String szStr = FormatHumanBytes(item.byteSize);
                    tbl.TextCell(ui.AllocString(szStr.as_ref()));
                }
                tbl.TextCell(item.preview.as_ref());

                if (row.DoubleClicked() && item.canDrill && onDrill) {
                    onDrill(item.step);
                }
            }
        }

        if (!ui.WantsTextInput() &&
            m_selectedItemRow >= 0 &&
            keel::as<keel::usize>(m_selectedItemRow) < indices.size() &&
            ui.ConsumeAction(KeyAction::Confirm)) {
            const auto& selItem = snapshot.children[indices[keel::as<keel::usize>(m_selectedItemRow)]];
            if (selItem.canDrill && onDrill) {
                onDrill(selItem.step);
            }
        }
        if (isOverlayMode || isBottomBar) {
            renderFilterBar();
        }
        return;
    }

    bool hasAnyTagCode = false;
    keel::Array<keel::usize> attrIndices{};
    attrIndices.reserve(snapshot.attributes.size());
    for (keel::usize i = 0u; i < snapshot.attributes.size(); ++i) {
        const auto& a = snapshot.attributes[i];
        if (!a.tagText.empty()) {
            hasAnyTagCode = true;
        }
        if (query.empty() ||
            ContainsCaseInsensitive(a.key.as_ref(), query) ||
            ContainsCaseInsensitive(a.tagText.as_ref(), query) ||
            ContainsCaseInsensitive(a.valueText.as_ref(), query)) {
            attrIndices.push_back(i);
        }
    }

    if (hasAnyTagCode) {
        TableColumn cols[4] = {
            {.title = "Tag",     .width = 104.0f, .minWidth = 84.0f},
            {.title = "Keyword", .width = 190.0f, .minWidth = 110.0f},
            {.title = "VR",      .width = 56.0f,  .minWidth = 44.0f},
            {.title = "Value",   .flex = 1.0f,    .minWidth = 160.0f}
        };
        auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 4u), {
            .totalRows = attrIndices.size(),
            .selectedRow = m_selectedAttrRow,
            .emptyText = "No matching tags",
            .size = UiSize::Sm,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch,
            .border = {.width = 0.0f}
        });
        while (auto row = tbl.NextRow()) {
            const auto& a = snapshot.attributes[attrIndices[row.Index()]];
            tbl.TextCell(a.tagText.as_ref());
            tbl.TextCell(a.key.as_ref());
            tbl.TextCell(a.vrText.as_ref());
            tbl.TextCell(a.valueText.as_ref());
            if (row.DoubleClicked()) {
                ui.SetClipboardText(a.valueText.as_ref());
            }
        }
    } else {
        TableColumn cols[3] = {
            {.title = "Attribute", .width = 200.0f, .minWidth = 110.0f},
            {.title = "Type",      .width = 110.0f, .minWidth = 72.0f},
            {.title = "Value",     .flex = 1.0f,    .minWidth = 160.0f}
        };
        auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 3u), {
            .totalRows = attrIndices.size(),
            .selectedRow = m_selectedAttrRow,
            .emptyText = "No attributes attached",
            .size = UiSize::Sm,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch,
            .border = {.width = 0.0f}
        });
        while (auto row = tbl.NextRow()) {
            const auto& a = snapshot.attributes[attrIndices[row.Index()]];
            tbl.TextCell(a.key.as_ref());
            tbl.TextCell(a.vrText.empty() ? keel::StringRef("string") : a.vrText.as_ref());
            tbl.TextCell(a.valueText.as_ref());
            if (row.DoubleClicked()) {
                ui.SetClipboardText(a.valueText.as_ref());
            }
        }
    }

    if (isOverlayMode || isBottomBar) {
        renderFilterBar();
    }
}

} // namespace guikit::inspector
