#include "guikit/inspector/views/container_inspector_view.hpp"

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

keel::String FormatHumanBytes(keel::u64 bytes) {
    if (bytes == 0u) {
        return keel::String::from("-");
    }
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

} // namespace

void ContainerInspectorView::ResetForTarget() noexcept {
    m_selectedItemRow = -1;
    m_selectedAttrRow = -1;
    m_filterQuery.clear();
}

void ContainerInspectorView::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectNodeSnapshot& snapshot
) {
    const bool hasItems = !snapshot.children.empty();
    const bool hasAttrs = !snapshot.attributes.empty();
    if (hasItems && hasAttrs) {
        tb.Option(m_tab, ContainerInspectorTab::Items, {
            .text = keel::format("Items ({})", snapshot.children.size()).as_ref(),
            .icon = Icon::Folder()
        });
        tb.Option(m_tab, ContainerInspectorTab::Attributes, {
            .text = keel::format("Attributes ({})", snapshot.attributes.size()).as_ref(),
            .icon = Icon::Info()
        });
    }
}

void ContainerInspectorView::Render(
    Context& ui,
    const InspectNodeSnapshot& snapshot,
    DrillCallback onDrill,
    bool showInternalToolbar
) {
    const bool hasItems = !snapshot.children.empty();
    const bool hasAttrs = !snapshot.attributes.empty();
    ContainerInspectorTab effTab = m_tab;
    if (effTab == ContainerInspectorTab::Items && !hasItems && hasAttrs) {
        effTab = ContainerInspectorTab::Attributes;
    } else if (effTab == ContainerInspectorTab::Attributes && !hasAttrs && hasItems) {
        effTab = ContainerInspectorTab::Items;
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    // Filter & sub-tab bar
    {
        auto topBar = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 6.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(topBar);

        if (showInternalToolbar && hasItems && hasAttrs) {
            if (Button(ui, ui.Format("Items ({})", snapshot.children.size()), {
                    .icon = Icon::Folder(),
                    .size = UiSize::Sm,
                    .style = effTab == ContainerInspectorTab::Items ? ButtonStyle::Soft : ButtonStyle::Ghost,
                    .variant = effTab == ContainerInspectorTab::Items ? UiVariant::Primary : UiVariant::Default
                }).clicked) {
                m_tab = ContainerInspectorTab::Items;
                effTab = m_tab;
            }
            if (Button(ui, ui.Format("Attributes ({})", snapshot.attributes.size()), {
                    .icon = Icon::Info(),
                    .size = UiSize::Sm,
                    .style = effTab == ContainerInspectorTab::Attributes ? ButtonStyle::Soft : ButtonStyle::Ghost,
                    .variant = effTab == ContainerInspectorTab::Attributes ? UiVariant::Primary : UiVariant::Default
                }).clicked) {
                m_tab = ContainerInspectorTab::Attributes;
                effTab = m_tab;
            }
        }

        InputField(ui, m_filterQuery, {
            .placeholder = effTab == ContainerInspectorTab::Items
                ? "Filter items by name, type, or preview..."
                : "Filter attributes / tags...",
            .prefix = Icon::Search(),
            .blurOnSubmit = false,
            .showPlaceholderWhenFocused = true,
            .clearable = true,
            .size = UiSize::Sm,
            .width = SizeMode::Stretch
        });
    }

    const keel::StringRef query = m_filterQuery.as_ref().trim();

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

        // Insertion/shell sort on filtered indices when sorted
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

        auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 5u), {
            .totalRows = indices.size(),
            .selectedRow = m_selectedItemRow,
            .sortColumn = m_sortCol,
            .sortDirection = m_sortDir,
            .emptyText = "No matching items",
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
            const keel::String szStr = FormatHumanBytes(item.byteSize);
            tbl.TextCell(ui.AllocString(szStr.as_ref()));
            tbl.TextCell(item.preview.as_ref());

            if (row.DoubleClicked() && item.canDrill && onDrill) {
                onDrill(item.step);
            }
        }

        if (ui.IsKeyPressed(Key::Enter) &&
            m_selectedItemRow >= 0 &&
            keel::as<keel::usize>(m_selectedItemRow) < indices.size()) {
            const auto& selItem = snapshot.children[indices[keel::as<keel::usize>(m_selectedItemRow)]];
            if (selItem.canDrill && onDrill) {
                onDrill(selItem.step);
            }
        }
        return;
    }

    // Attributes / Tags Tab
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
}

} // namespace guikit::inspector
