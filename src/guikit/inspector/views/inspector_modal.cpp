#include "guikit/inspector/views/inspector_modal.hpp"

#include "guikit/core.hpp"

namespace guikit::inspector {

void InspectorModal::Open(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    m_view.OpenTarget(rootUri, path);
    m_open = !rootUri.empty();
}

void InspectorModal::Close() noexcept {
    m_open = false;
    m_view.Clear();
}

void InspectorModal::Render(
    Context& ui,
    IInspectSource& source,
    keel::ArrayRef<InspectHostAction> hostActions,
    keel::Function<void(const InspectActionContext& ctx)> onHostAction
) {
    if (!m_open || !m_view.HasTarget()) {
        return;
    }

    ModalOptions modalOpts{};
    modalOpts.backdropOpacity = 0.58f;
    modalOpts.closeOnBackdrop = !m_fullscreen;
    modalOpts.closeOnEscape = true;
    modalOpts.padding = m_fullscreen ? Padding::All(0.0f) : Padding::Symmetric(44.0f, 32.0f);
    modalOpts.role = ModalRole::Window;

    bool openFlag = m_open;
    if (auto modal = Modal(ui, openFlag, modalOpts)) {
        bool requestClose = false;
        InspectorViewOptions viewOpts{};
        viewOpts.showTitleBar = true;
        viewOpts.showFullscreenButton = true;
        viewOpts.showCloseButton = true;
        viewOpts.isFullscreen = m_fullscreen;
        viewOpts.width = SizeMode::Stretch;
        viewOpts.height = SizeMode::Stretch;
        viewOpts.border = m_fullscreen
            ? Border{.width = 0.0f, .radius = 0.0f}
            : Border::Solid(1.0f, StateColor::FromColor(ui.GetThemePalette().border), 10.0f);
        viewOpts.hostActions = hostActions;
        viewOpts.onHostAction = keel::move(onHostAction);
        viewOpts.onToggleFullscreen = [this]() noexcept {
            m_fullscreen = !m_fullscreen;
        };
        viewOpts.onClose = [&requestClose]() noexcept {
            requestClose = true;
        };

        m_view.Render(ui, source, viewOpts);

        if (requestClose) {
            modal.Close();
            openFlag = false;
        }
    }

    if (!openFlag) {
        Close();
    }
}

} // namespace guikit::inspector
