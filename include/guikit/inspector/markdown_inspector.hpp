#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_text_session.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/inspector/text_inspector.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Active layout sub-mode inside `MarkdownInspector`.
enum class MarkdownSubMode : keel::u8 {
    Preview = 0u, ///< Rendered GitHub-Flavored Markdown reading view
    Split   = 1u, ///< Side-by-side live `TextInspector` source editor + `guikit::Markdown` preview
    Source  = 2u  ///< Full-width `TextInspector` Markdown source editor
};

/// Rich Markdown Document Inspector & Live Split Editor widget (`.md` / `.markdown`).
/// Shares `InspectTextSession` with `TextInspector` so unsaved edits, Undo/Redo history, and
/// interactive `- [ ]` task checkbox mutations stay 100% synchronized across `Preview`, `Split`,
/// `Source`, and `DataInspector` `View As -> Text`.
class MarkdownInspector {
public:
    using NavigateLinkCallback = keel::Function<void(keel::StringRef relativeTarget)>;

    MarkdownInspector() = default;
    ~MarkdownInspector() noexcept = default;

    MarkdownInspector(const MarkdownInspector&) = delete;
    MarkdownInspector& operator=(const MarkdownInspector&) = delete;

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

    void RenderWithSession(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTextMeta& meta,
        InspectTextSession& session,
        InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable,
        bool showInternalToolbar = false,
        NavigateLinkCallback onNavigateRelativeLink = {}
    );

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTextMeta& meta,
        InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable,
        bool showInternalToolbar = false,
        NavigateLinkCallback onNavigateRelativeLink = {}
    );

    [[nodiscard]] MarkdownSubMode SubMode() const noexcept { return m_subMode; }
    void SetSubMode(MarkdownSubMode mode) noexcept { m_subMode = mode; }

    [[nodiscard]] keel::f32 SplitRatio() const noexcept { return m_splitRatio; }
    void SetSplitRatio(keel::f32 ratio) noexcept { m_splitRatio = ratio; }

    [[nodiscard]] TextInspector& SourceEditor() noexcept { return m_sourceEditor; }
    void OpenFind() noexcept {
        if (m_subMode == MarkdownSubMode::Preview ||
            (m_subMode == MarkdownSubMode::Split && m_preferPreviewInSplit)) {
            m_pendingPreviewFind = true;
        } else {
            m_sourceEditor.Controller().OpenFind();
        }
    }

private:
    InspectTextSession m_ownedSession{};
    TextInspector m_sourceEditor{};
    MarkdownSubMode m_subMode = MarkdownSubMode::Preview;
    keel::f32 m_splitRatio = 0.50f;
    keel::f32 m_previewZoom = 1.0f;
    bool m_pendingPreviewFind = false;
    bool m_lastPreviewFocused = false;
    bool m_lastPreviewSearchOpen = false;
    bool m_preferPreviewInSplit = false;
    keel::String m_targetKey{};
};

} // namespace guikit::inspector
