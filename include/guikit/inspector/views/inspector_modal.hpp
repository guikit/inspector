#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/views/inspector_view.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Full-featured modal window (`82% <-> 100%` viewport, `ModalRole::Window`) hosting `InspectorView`.
/// Used directly by `Commander`, `NumKit IDE`, and any host application needing instant file/data inspection.
class InspectorModal {
public:
    InspectorModal() = default;
    ~InspectorModal() noexcept = default;

    InspectorModal(const InspectorModal&) = delete;
    InspectorModal& operator=(const InspectorModal&) = delete;

    void Open(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path = {});
    void Close() noexcept;

    [[nodiscard]] bool IsOpen() const noexcept { return m_open && m_view.HasTarget(); }
    [[nodiscard]] bool IsFullscreen() const noexcept { return m_fullscreen; }
    void SetFullscreen(bool fullscreen) noexcept { m_fullscreen = fullscreen; }

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::ArrayRef<InspectHostAction> hostActions = {},
        keel::Function<void(const InspectActionContext& ctx)> onHostAction = {}
    );

    [[nodiscard]] InspectorView& View() noexcept { return m_view; }
    [[nodiscard]] const InspectorView& View() const noexcept { return m_view; }

private:
    InspectorView m_view{};
    bool m_open = false;
    bool m_fullscreen = false;
};

} // namespace guikit::inspector
