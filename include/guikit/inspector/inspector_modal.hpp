#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/data_inspector.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Full-featured modal window (`82% <-> 100%` viewport, `ModalRole::Window`) hosting `DataInspector`.
/// Used directly by `Commander`, `NumKit IDE`, and any host application needing instant file/data inspection.
class InspectorModal {
public:
    InspectorModal() = default;
    ~InspectorModal() noexcept = default;

    InspectorModal(const InspectorModal&) = delete;
    InspectorModal& operator=(const InspectorModal&) = delete;

    void Open(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path = {},
        InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable
    );
    void Close() noexcept;

    [[nodiscard]] bool IsOpen() const noexcept { return m_open && m_inspector.HasTarget(); }
    [[nodiscard]] bool IsFullscreen() const noexcept { return m_fullscreen; }
    void SetFullscreen(bool fullscreen) noexcept { m_fullscreen = fullscreen; }

    [[nodiscard]] InspectorEditMode EditMode() const noexcept { return m_editMode; }
    void SetEditMode(InspectorEditMode mode) noexcept { m_editMode = mode; }

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::ArrayRef<InspectHostAction> hostActions = {},
        keel::Function<void(const InspectActionContext& ctx)> onHostAction = {}
    );

    [[nodiscard]] DataInspector& Inspector() noexcept { return m_inspector; }
    [[nodiscard]] const DataInspector& Inspector() const noexcept { return m_inspector; }

private:
    DataInspector m_inspector{};
    InspectorEditMode m_editMode = InspectorEditMode::ReadOnlyToggleable;
    bool m_open = false;
    bool m_fullscreen = false;
};

} // namespace guikit::inspector
