#include "guikit/inspector/text_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/number.h"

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

bool ParseWindowJumpSpec(keel::StringRef raw, keel::u64 maxStartOff, keel::u64& outOffset) noexcept {
    keel::StringRef s = raw.trim();
    if (s.empty()) {
        return false;
    }
    if (s.back() == '%') {
        const keel::StringRef numPart = s.substr(0u, s.size() - 1u).trim();
        auto pctRes = keel::parse_f64(numPart);
        if (!pctRes) {
            return false;
        }
        keel::f64 pct = pctRes.value();
        if (pct < 0.0) pct = 0.0;
        if (pct > 100.0) pct = 100.0;
        outOffset = keel::as<keel::u64>((pct / 100.0) * keel::as<keel::f64>(maxStartOff) + 0.5);
        return true;
    }
    if (s.size() > 2u && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        auto hexRes = keel::parse_u64(s.substr(2u), 16);
        if (!hexRes) {
            return false;
        }
        outOffset = hexRes.value() > maxStartOff ? maxStartOff : hexRes.value();
        return true;
    }
    auto decRes = keel::parse_u64(s, 10);
    if (!decRes) {
        return false;
    }
    outOffset = decRes.value() > maxStartOff ? maxStartOff : decRes.value();
    return true;
}

} // namespace

void TextInspector::ResetForTarget() noexcept {
    m_controller.CloseOverlays();
    m_controller.ScrollToTop();
    m_windowJumpInput.clear();
    m_lastEditorFocused = false;
    m_lastSearchOpen = false;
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
    }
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
    bool showInternalToolbar,
    bool captureUnfocusedShortcuts
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    if (m_targetKey != key) {
        m_controller.CloseOverlays();
        m_controller.ScrollToTop();
        m_lastEditorFocused = false;
        m_lastSearchOpen = false;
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

    const bool hasEditToolbar = showInternalToolbar &&
                                session.IsSourceWritable() &&
                                editMode != InspectorEditMode::ReadOnly;
    if (hasEditToolbar) {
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
        const keel::u64 curOff = session.RequestedWindowOffset();
        const keel::u64 step = InspectTextSession::kDefaultWindowBytes;
        const keel::u64 total = session.TotalBytes();
        const keel::u64 maxStart = total > step ? (total - step) : 0u;

        if (Button(ui, "Prev", {
                .icon = Icon::ChevronLeft(),
                .tooltip = "Previous 256 KiB window",
                .disabled = curOff == 0u,
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            const keel::u64 prevOff = curOff > step ? (curOff - step) : 0u;
            keel::discard(session.LoadWindow(source, rootUri, path, prevOff, pending));
            m_controller.ScrollToTop();
        }

        keel::f64 pctVal = maxStart > 0u
            ? (100.0 * keel::as<keel::f64>(keel::min(maxStart, curOff)) / keel::as<keel::f64>(maxStart))
            : 0.0;
        if (Slider(ui, pctVal, 0.0, 100.0, SliderOptions{
                .valueFormat = "{:.1f}%",
                .tooltip = "Scrub file offset across large read-only stream",
                .size = UiSize::Sm,
                .width = AxisSize::Fixed(180.0f)
            }).changed) {
            const keel::u64 targetOff = keel::as<keel::u64>((pctVal / 100.0) * keel::as<keel::f64>(maxStart) + 0.5);
            keel::discard(session.LoadWindow(source, rootUri, path, targetOff, pending));
            m_controller.ScrollToTop();
        }

        if (Button(ui, "Next", {
                .icon = Icon::ChevronRight(),
                .tooltip = "Next 256 KiB window",
                .disabled = (curOff >= maxStart),
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            const keel::u64 nextOff = (curOff + step < maxStart) ? (curOff + step) : maxStart;
            keel::discard(session.LoadWindow(source, rootUri, path, nextOff, pending));
            m_controller.ScrollToTop();
        }

        const Response jumpResp = InputField(ui, m_windowJumpInput, {
            .placeholder = "Offset / % (e.g. 50% or 0x100000)",
            .clearable = true,
            .size = UiSize::Sm,
            .width = AxisSize::Fixed(190.0f)
        });
        const bool jumpBtn = Button(ui, "Jump", {
            .size = UiSize::Sm,
            .style = ButtonStyle::Soft
        }).clicked;
        if (jumpResp.submitted || jumpBtn) {
            keel::u64 targetOff = 0u;
            if (ParseWindowJumpSpec(m_windowJumpInput.as_ref(), maxStart, targetOff)) {
                keel::discard(session.LoadWindow(source, rootUri, path, targetOff, pending));
                m_controller.ScrollToTop();
            }
        }

        Text(ui, ui.Format(
            "{} .. {} of {}",
            FormatHumanBytes(session.WindowOffset()).as_ref(),
            FormatHumanBytes(keel::min<keel::u64>(total, session.WindowOffset() + session.Document().ByteLength())).as_ref(),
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
    edOpts.toolbarSize = UiSize::Sm;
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

    if (captureUnfocusedShortcuts && !m_lastEditorFocused) {
        if (ui.ConsumeAction(KeyAction::Find)) {
            m_controller.OpenFind();
        } else if (session.IsEditingEnabled() && ui.ConsumeAction(KeyAction::Replace)) {
            m_controller.OpenReplace();
        } else if (ui.ConsumeAction(KeyAction::GoToLine)) {
            m_controller.OpenGoToLine();
        }
    }

    const CodeEditorResponse edRes = edOpts.readOnly
        ? CodeEditor(ui, static_cast<const TextDocument&>(session.Document()), edOpts)
        : CodeEditor(ui, session.Document(), edOpts);

    m_lastEditorFocused = edRes.focused;
    m_lastSearchOpen = edRes.searchOpen;

    if (captureUnfocusedShortcuts && !edRes.focused) {
        if (ui.ConsumeAction(KeyAction::Find)) {
            m_controller.OpenFind();
            ui.RequestRepaint(2);
        } else if (session.IsEditingEnabled() && ui.ConsumeAction(KeyAction::Replace)) {
            m_controller.OpenReplace();
            ui.RequestRepaint(2);
        } else if (ui.ConsumeAction(KeyAction::GoToLine)) {
            m_controller.OpenGoToLine();
            ui.RequestRepaint(2);
        }
    }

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
