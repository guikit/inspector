#include "guikit/inspector/text_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"
#include "keel/fs.h"

namespace guikit::inspector {

namespace {

SyntaxConfig ResolveInspectorSyntax(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta
) noexcept {
    if (!meta.languageHint.empty()) {
        const SyntaxConfig byLang = SyntaxConfig::ForLanguage(meta.languageHint.as_ref());
        if (byLang.enabled) {
            return byLang;
        }
        const SyntaxConfig byHintFile = SyntaxConfig::ForFilename(meta.languageHint.as_ref());
        if (byHintFile.enabled) {
            return byHintFile;
        }
    }
    if (!path.empty() && path.back().kind == InspectStepKind::Child && !path.back().name.empty()) {
        const SyntaxConfig byLeaf = SyntaxConfig::ForFilename(path.back().name.as_ref());
        if (byLeaf.enabled) {
            return byLeaf;
        }
    }
    return SyntaxConfig::ForFilename(keel::path_basename(rootUri));
}

keel::StringRef FormatEolLabel(keel::EolKind eol) noexcept {
    return keel::eol_kind_name(eol);
}

} // namespace

void TextInspector::ResetForTarget() noexcept {
    m_controller.CloseOverlays();
    m_controller.ScrollToTop();
    m_ownedSession.Reset();
}

void TextInspector::RenderToolbarControls(
    ToolbarScope& tb,
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    InspectTextSession& session,
    InspectorEditMode editMode
) {
    if (session.IsSourceWritable() && editMode != InspectorEditMode::ReadOnly) {
        bool editing = session.IsEditingEnabled();
        if (tb.Toggle(editing, {
                .text = editing ? "Editing" : "Read-Only",
                .icon = editing ? Icon::Edit() : Icon::Eye(),
                .tooltip = editing
                    ? "Lock editor back to read-only inspection"
                    : "Unlock document for live editing"
            }).clicked) {
            session.SetEditingEnabled(editing);
        }

        if (tb.Action({
                .text = "Save",
                .icon = Icon::Save(),
                .tooltip = ui.FormatTooltip("Save changes", KeyAction::Save),
                .disabled = !session.IsDirty()
            }).clicked) {
            keel::discard(session.Save(source, rootUri, path));
        }

        if (session.IsEditingEnabled()) {
            if (tb.Action({
                    .icon = Icon::ArrowLeft(),
                    .square = true,
                    .tooltip = ui.FormatTooltip("Undo", KeyAction::Undo),
                    .disabled = !session.Document().CanUndo()
                }).clicked) {
                keel::discard(session.Document().Undo());
            }
            if (tb.Action({
                    .icon = Icon::ArrowRight(),
                    .square = true,
                    .tooltip = ui.FormatTooltip("Redo", KeyAction::Redo),
                    .disabled = !session.Document().CanRedo()
                }).clicked) {
                keel::discard(session.Document().Redo());
            }
        }
        tb.Separator();
    }

    if (tb.Action({
            .text = "Find",
            .icon = Icon::Search(),
            .tooltip = ui.FormatTooltip("Find in document", KeyAction::Find)
        }).clicked) {
        m_controller.OpenFind();
    }
    if (session.IsEditingEnabled()) {
        if (tb.Action({
                .text = "Replace",
                .tooltip = ui.FormatTooltip("Find and Replace", KeyAction::Replace)
            }).clicked) {
            m_controller.OpenReplace();
        }
    }
    if (tb.Action({
            .text = "Go to Line",
            .tooltip = ui.FormatTooltip("Jump to line number", KeyAction::GoToLine)
        }).clicked) {
        m_controller.OpenGoToLine();
    }

    tb.Separator();
    tb.Toggle(m_wordWrap, {
        .text = "Wrap",
        .tooltip = "Toggle soft word wrapping"
    });
    tb.Toggle(m_showMinimap, {
        .text = "Minimap",
        .tooltip = "Toggle syntax-colored overview minimap"
    });
    tb.Toggle(m_showWhitespace, {
        .text = "WS",
        .tooltip = "Show spaces, tabs, and line breaks"
    });
}

void TextInspector::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta,
    InspectorEditMode editMode,
    bool showInternalToolbar
) {
    RenderWithSession(ui, source, rootUri, path, meta, m_ownedSession, editMode, showInternalToolbar);
}

void TextInspector::RenderWithSession(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta,
    InspectTextSession& session,
    InspectorEditMode editMode,
    bool showInternalToolbar
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    if (m_targetKey != key) {
        m_controller.CloseOverlays();
        m_controller.ScrollToTop();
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
        if (session.IsDirty()) {
            tb.Spacer();
            tb.Label("Modified", true);
        }
    }

    if (session.IsWindowed() && session.TotalBytes() > InspectTextSession::kDefaultWindowBytes) {
        auto winBar = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 4.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(winBar);

        Tag(ui, "Large File Window (Read-Only)", {.size = UiSize::Sm, .variant = UiVariant::Warning});
        const keel::u64 curOff = session.WindowOffset();
        const keel::u64 step = InspectTextSession::kDefaultWindowBytes;
        const keel::u64 total = session.TotalBytes();

        if (Button(ui, "Prev 256 KiB", {
                .icon = Icon::ChevronLeft(),
                .disabled = curOff == 0u,
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            const keel::u64 prevOff = curOff > step ? (curOff - step) : 0u;
            keel::discard(session.LoadWindow(source, rootUri, path, prevOff, pending));
            m_controller.ScrollToTop();
        }
        if (Button(ui, "Next 256 KiB", {
                .icon = Icon::ChevronRight(),
                .disabled = (curOff + step >= total),
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            keel::discard(session.LoadWindow(source, rootUri, path, curOff + step, pending));
            m_controller.ScrollToTop();
        }
        Text(ui, ui.Format(
            "Bytes {} .. {} of {}",
            FormatHumanBytes(curOff).as_ref(),
            FormatHumanBytes(keel::min<keel::u64>(total, curOff + session.Document().ByteLength())).as_ref(),
            FormatHumanBytes(total).as_ref()
        ), {.role = TextRole::CodeSmall, .variant = UiVariant::Muted});
    }

    if (!session.SaveError().empty()) {
        auto errBar = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 4.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(errBar);
        Text(ui, session.SaveError(), {.role = TextRole::LabelSmall, .variant = UiVariant::Danger});
        Spacer(ui);
        if (Button(ui, "Dismiss", {.size = UiSize::Sm, .style = ButtonStyle::Ghost}).clicked) {
            session.ClearSaveError();
        }
    }

    if (!ready) {
        EmptyState(ui, {
            .title = pending ? "Loading text document..." : "Unable to load text content",
            .description = rootUri,
            .icon = Icon::Info()
        });
        if (pending) {
            ui.RequestRepaint(2);
        }
        return;
    }

    const SyntaxConfig syntax = ResolveInspectorSyntax(rootUri, path, meta);

    CodeEditorOptions edOpts{};
    edOpts.readOnly = !session.IsEditingEnabled();
    edOpts.showLineNumbers = true;
    edOpts.monospace = true;
    edOpts.wordWrap = m_wordWrap;
    edOpts.allowZoom = true;
    edOpts.syntax = syntax;
    edOpts.size = UiSize::Md;
    edOpts.width = SizeMode::Stretch;
    edOpts.height = SizeMode::Stretch;
    edOpts.style = FieldStyle::Borderless;
    edOpts.border = {.width = 0.0f, .radius = 0.0f};
    edOpts.showMinimap = m_showMinimap;
    edOpts.scrollbarMode = m_showMinimap ? EditorScrollbarMode::Minimap : EditorScrollbarMode::Standard;
    edOpts.showStatusBar = false;
    edOpts.showIndentGuides = true;
    edOpts.showWhitespace = m_showWhitespace;
    edOpts.codeFolding = m_codeFolding && syntax.enabled;
    edOpts.enableSearch = true;
    edOpts.highlightOccurrences = true;
    edOpts.matchBrackets = true;
    edOpts.controller = m_controller;

    const CodeEditorResponse edRes = edOpts.readOnly
        ? CodeEditor(ui, static_cast<const TextDocument&>(session.Document()), edOpts)
        : CodeEditor(ui, session.Document(), edOpts);

    // Rich editor status bar
    {
        auto sb = StatusBar(ui, {.size = UiSize::Sm});
        keel::discard(sb);

        Text(ui, ui.Format("Ln {}, Col {}", edRes.cursorLine, edRes.cursorColumn), {
            .role = TextRole::CodeSmall
        });
        if (edRes.selectionEnd > edRes.selectionStart) {
            Text(ui, ui.Format("({} selected)", edRes.selectionEnd - edRes.selectionStart), {
                .role = TextRole::CodeSmall,
                .variant = UiVariant::Info
            });
        }
        Text(ui, ui.Format("{} lines", edRes.totalLines), {
            .role = TextRole::CodeSmall,
            .variant = UiVariant::Muted
        });

        Spacer(ui);

        if (session.IsEditingEnabled()) {
            const keel::EolKind nextEol = (session.Eol() == keel::EolKind::CrLf)
                ? keel::EolKind::Lf
                : keel::EolKind::CrLf;
            if (Button(ui, FormatEolLabel(session.Eol()), {
                    .tooltip = "Toggle line ending style on save (LF / CRLF)",
                    .size = UiSize::Xs,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                session.SetEol(nextEol);
            }
        } else {
            Text(ui, FormatEolLabel(session.Eol()), {
                .role = TextRole::CodeSmall,
                .variant = UiVariant::Muted
            });
        }

        Text(ui, keel::text_encoding_name(session.Encoding()), {
            .role = TextRole::CodeSmall,
            .variant = UiVariant::Muted
        });
        Text(ui, syntax.languageName, {
            .role = TextRole::CodeSmall,
            .variant = UiVariant::Muted
        });
        Text(ui, ui.AllocString(FormatHumanBytes(session.TotalBytes()).as_ref()), {
            .role = TextRole::CodeSmall,
            .variant = UiVariant::Muted
        });
    }

    if (pending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
