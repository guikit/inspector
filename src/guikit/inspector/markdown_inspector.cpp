#include "guikit/inspector/markdown_inspector.hpp"

#include "guikit/core.hpp"

namespace guikit::inspector {

namespace {

bool IsExternalUri(keel::StringRef url) noexcept {
    return url.starts_with("http://") ||
           url.starts_with("https://") ||
           url.starts_with("mailto:");
}

} // namespace

void MarkdownInspector::ResetForTarget() noexcept {
    m_ownedSession.Reset();
    m_sourceEditor.ResetForTarget();
    m_previewZoom = 1.0f;
    m_pendingPreviewFind = false;
    m_lastPreviewFocused = false;
    m_lastPreviewSearchOpen = false;
    m_preferPreviewInSplit = false;
}

void MarkdownInspector::RenderToolbarControls(
    ToolbarScope& tb,
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    InspectTextSession& session,
    InspectorEditMode editMode
) {
    tb.Option(m_subMode, MarkdownSubMode::Preview, {
        .text = "Preview",
        .icon = Icon::Eye(),
        .tooltip = "Rendered Markdown document view"
    });
    tb.Option(m_subMode, MarkdownSubMode::Split, {
        .text = "Split",
        .icon = Icon::PanelRight(),
        .tooltip = "Side-by-side Markdown source editor and live preview"
    });
    tb.Option(m_subMode, MarkdownSubMode::Source, {
        .text = "Source",
        .icon = Icon::Edit(),
        .tooltip = "Markdown source code editor"
    });

    if (session.IsSourceWritable() && editMode != InspectorEditMode::ReadOnly) {
        tb.Separator();
        bool editing = session.IsEditingEnabled();
        if (tb.Toggle(editing, {
                .text = editing ? "Editing" : "Read-Only",
                .icon = editing ? Icon::Edit() : Icon::Eye(),
                .tooltip = editing
                    ? "Lock Markdown document to read-only"
                    : "Unlock Markdown document for editing and task checkbox toggling"
            }).clicked) {
            session.SetEditingEnabled(editing);
        }
        if (tb.Action({
                .text = "Save",
                .icon = Icon::Save(),
                .tooltip = ui.FormatTooltip("Save Markdown document", KeyAction::Save),
                .disabled = !session.IsDirty()
            }).clicked) {
            keel::discard(session.Save(source, rootUri, path));
        }
    }

    if (m_subMode != MarkdownSubMode::Source) {
        tb.Separator();
        if (tb.Action({
                .icon = Icon::Minus(),
                .square = true,
                .tooltip = ui.FormatTooltip("Zoom Out", KeyAction::ZoomOut),
                .disabled = m_previewZoom <= 0.55f
            }).clicked) {
            m_previewZoom = m_previewZoom > 0.60f ? (m_previewZoom - 0.10f) : 0.50f;
        }
        if (tb.Action({
                .text = ui.Format("{:.0f}%", keel::as<keel::f64>(m_previewZoom * 100.0f)),
                .tooltip = ui.FormatTooltip("Reset Zoom to 100%", KeyAction::ZoomReset)
            }).clicked) {
            m_previewZoom = 1.0f;
        }
        if (tb.Action({
                .icon = Icon::Plus(),
                .square = true,
                .tooltip = ui.FormatTooltip("Zoom In", KeyAction::ZoomIn),
                .disabled = m_previewZoom >= 2.95f
            }).clicked) {
            m_previewZoom = m_previewZoom < 2.90f ? (m_previewZoom + 0.10f) : 3.00f;
        }
    }
}

void MarkdownInspector::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta,
    InspectorEditMode editMode,
    bool showInternalToolbar,
    NavigateLinkCallback onNavigateRelativeLink
) {
    RenderWithSession(
        ui,
        source,
        rootUri,
        path,
        meta,
        m_ownedSession,
        editMode,
        showInternalToolbar,
        keel::move(onNavigateRelativeLink)
    );
}

void MarkdownInspector::RenderWithSession(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta,
    InspectTextSession& session,
    InspectorEditMode editMode,
    bool showInternalToolbar,
    NavigateLinkCallback onNavigateRelativeLink
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    if (m_targetKey != key) {
        m_sourceEditor.ResetForTarget();
        m_pendingPreviewFind = false;
        m_lastPreviewFocused = false;
        m_lastPreviewSearchOpen = false;
        m_preferPreviewInSplit = false;
        m_targetKey = keel::move(key);
    }

    bool pending = false;
    const bool ready = session.EnsureLoaded(source, rootUri, path, meta, editMode, pending);

    if (ready && session.IsDirty() && session.IsSourceWritable()) {
        if (ui.ConsumeAction(KeyAction::Save)) {
            keel::discard(session.Save(source, rootUri, path));
        }
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar) {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        RenderToolbarControls(tb, ui, source, rootUri, path, session, editMode);
        tb.Spacer();
        if (session.IsDirty()) {
            tb.Label("Modified", true);
        }
        if (tb.Action({
                .text = "Copy MD",
                .icon = Icon::Copy(),
                .tooltip = "Copy full Markdown source to clipboard"
            }).clicked && ready) {
            ui.SetClipboardText(session.FlatUtf8());
        }
    }

    if (!ready) {
        EmptyState(ui, {
            .title = pending ? "Loading Markdown document..." : "Unable to load Markdown document",
            .description = rootUri,
            .icon = Icon::Info()
        });
        if (pending) {
            ui.RequestRepaint(2);
        }
        return;
    }

    auto renderPreviewPane = [&](bool centeredReadingColumn, bool captureUnfocusedFind) {
        if (captureUnfocusedFind && !m_lastPreviewFocused && ui.ConsumeAction(KeyAction::Find)) {
            m_pendingPreviewFind = true;
        }
        const bool reqSearch = m_pendingPreviewFind;
        m_pendingPreviewFind = false;

        auto scroll = ScrollArea(ui, {
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch
        });
        keel::discard(scroll);

        MarkdownOptions mdOpts{};
        mdOpts.allowZoom = true;
        mdOpts.zoom = m_previewZoom;
        mdOpts.documentPadding = centeredReadingColumn ? 24.0f : 16.0f;
        if (centeredReadingColumn) {
            mdOpts.maxContentWidth = 860.0f;
        }
        mdOpts.headingDividers = true;
        mdOpts.codeLineNumbers = true;
        mdOpts.syntaxHighlight = true;
        mdOpts.showCopyButton = true;
        mdOpts.enableSelection = true;
        mdOpts.enableSearch = true;
        mdOpts.requestOpenSearch = reqSearch;
        mdOpts.interactiveTasks = session.IsEditingEnabled();
        mdOpts.width = SizeMode::Stretch;
        mdOpts.height = SizeMode::Fit;

        const MarkdownResponse mdRes = Markdown(ui, session.FlatUtf8(), mdOpts);
        m_lastPreviewFocused = mdRes.focused;
        m_lastPreviewSearchOpen = mdRes.searchOpen;
        if (captureUnfocusedFind && !mdRes.focused && ui.ConsumeAction(KeyAction::Find)) {
            m_pendingPreviewFind = true;
            ui.RequestRepaint(2);
        }
        if (mdRes.toggledTaskIndex >= 0 && session.IsEditingEnabled()) {
            keel::discard(session.ToggleMarkdownTask(mdRes.toggledTaskIndex, mdRes.toggledTaskChecked));
        }
        if (!mdRes.clickedLink.empty()) {
            if (IsExternalUri(mdRes.clickedLink)) {
                ui.OpenUrl(mdRes.clickedLink);
            } else if (!mdRes.clickedLink.starts_with("#") && onNavigateRelativeLink) {
                onNavigateRelativeLink(mdRes.clickedLink);
            }
        }
    };

    switch (m_subMode) {
        case MarkdownSubMode::Preview:
            renderPreviewPane(true, true);
            break;

        case MarkdownSubMode::Source:
            m_lastPreviewFocused = false;
            m_lastPreviewSearchOpen = false;
            m_sourceEditor.RenderWithSession(ui, source, rootUri, path, meta, session, editMode, false, true);
            break;

        case MarkdownSubMode::Split: {
            // Auto-unlock editing when user explicitly enters Split view on a toggleable writable file
            if (editMode == InspectorEditMode::ReadOnlyToggleable &&
                session.IsSourceWritable() &&
                !session.IsEditingEnabled()) {
                session.SetEditingEnabled(true);
            }
            auto split = SplitView(ui, m_splitRatio, {
                .orientation = Orientation::Horizontal,
                .minRatio = 0.20f,
                .maxRatio = 0.80f,
                .minFirstSize = 240.0f,
                .minSecondSize = 240.0f,
                .width = SizeMode::Stretch,
                .height = SizeMode::Stretch
            });
            {
                auto left = split.First();
                keel::discard(left);
                m_sourceEditor.RenderWithSession(ui, source, rootUri, path, meta, session, editMode, false, false);
            }
            {
                auto right = split.Second();
                keel::discard(right);
                renderPreviewPane(false, false);
            }
            if (m_lastPreviewFocused) {
                m_preferPreviewInSplit = true;
            } else if (m_sourceEditor.LastEditorFocused()) {
                m_preferPreviewInSplit = false;
            }
            if (ui.ConsumeAction(KeyAction::Find)) {
                if (m_preferPreviewInSplit) {
                    m_pendingPreviewFind = true;
                } else {
                    m_sourceEditor.Controller().OpenFind();
                }
                ui.RequestRepaint(2);
            } else if (!m_preferPreviewInSplit) {
                if (session.IsEditingEnabled() && ui.ConsumeAction(KeyAction::Replace)) {
                    m_sourceEditor.Controller().OpenReplace();
                    ui.RequestRepaint(2);
                } else if (ui.ConsumeAction(KeyAction::GoToLine)) {
                    m_sourceEditor.Controller().OpenGoToLine();
                    ui.RequestRepaint(2);
                }
            }
            break;
        }
    }

    if (pending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
