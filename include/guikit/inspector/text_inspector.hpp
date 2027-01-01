#pragma once

#include "guikit/context.hpp"
#include "guikit/fields/text_area.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_text_session.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Standalone & embeddable Source Code and Text Inspector / Editor widget.
/// Wraps `InspectTextSession` + `guikit::CodeEditor` + `SyntaxConfig::ForFilename` / `ForLanguage`
/// with Read-Only / Edit mode toggling, `KeyAction::Save`, Find & Replace, Go to Line, Word Wrap,
/// Minimap, Visible Whitespace, Code Folding, and a rich encoding / EOL / cursor telemetry bar.
class TextInspector {
public:
    TextInspector() = default;
    ~TextInspector() noexcept = default;

    TextInspector(const TextInspector&) = delete;
    TextInspector& operator=(const TextInspector&) = delete;

    void ResetForTarget() noexcept;

    void RenderToolbarControls(
        ToolbarScope& tb,
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        InspectTextSession& session,
        InspectorEditMode editMode
    );

    /// Renders against an external `InspectTextSession` (used by `DataInspector` and `MarkdownInspector::Split`).
    void RenderWithSession(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTextMeta& meta,
        InspectTextSession& session,
        InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable,
        bool showInternalToolbar = false,
        bool captureUnfocusedShortcuts = true
    );

    /// Standalone render overload managing its own internal `InspectTextSession`.
    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTextMeta& meta,
        InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable,
        bool showInternalToolbar = false
    );

    [[nodiscard]] TextAreaController& Controller() noexcept { return m_controller; }
    [[nodiscard]] const TextAreaController& Controller() const noexcept { return m_controller; }

    [[nodiscard]] bool WordWrap() const noexcept { return m_wordWrap; }
    void SetWordWrap(bool wrap) noexcept { m_wordWrap = wrap; }

    [[nodiscard]] bool ShowMinimap() const noexcept { return m_showMinimap; }
    void SetShowMinimap(bool show) noexcept { m_showMinimap = show; }

    [[nodiscard]] bool ShowWhitespace() const noexcept { return m_showWhitespace; }
    void SetShowWhitespace(bool show) noexcept { m_showWhitespace = show; }

    [[nodiscard]] bool CodeFolding() const noexcept { return m_codeFolding; }
    void SetCodeFolding(bool enabled) noexcept { m_codeFolding = enabled; }

    [[nodiscard]] InspectTextSession& OwnedSession() noexcept { return m_ownedSession; }
    [[nodiscard]] bool LastEditorFocused() const noexcept { return m_lastEditorFocused; }
    [[nodiscard]] bool LastSearchOpen() const noexcept { return m_lastSearchOpen; }

private:
    InspectTextSession m_ownedSession{};
    TextAreaController m_controller{};
    keel::String m_targetKey{};
    keel::String m_windowJumpInput{};
    bool m_wordWrap = false;
    bool m_showMinimap = false;
    bool m_showWhitespace = false;
    bool m_codeFolding = true;
    bool m_lastEditorFocused = false;
    bool m_lastSearchOpen = false;
};

} // namespace guikit::inspector
