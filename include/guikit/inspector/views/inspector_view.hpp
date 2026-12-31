#pragma once

#include "guikit/context.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/inspector/views/container_inspector_view.hpp"
#include "guikit/inspector/views/dicom_inspector_view.hpp"
#include "guikit/inspector/views/image_inspector_view.hpp"
#include "guikit/inspector/views/signal_inspector_view.hpp"
#include "guikit/inspector/views/tensor_inspector_view.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Chrome and host-integration options for `InspectorView`.
struct InspectorViewOptions {
    bool showTitleBar = true;
    bool showFullscreenButton = false;
    bool showCloseButton = false;
    bool isFullscreen = false;
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Stretch};
    Border border{.width = 0.0f, .radius = 0.0f};

    keel::ArrayRef<InspectHostAction> hostActions{};
    keel::Function<void(const InspectActionContext& ctx)> onHostAction{};
    keel::Function<void()> onToggleFullscreen{};
    keel::Function<void()> onClose{};
};

/// Unified multi-format Data, Signal, Image & DICOM Inspector shell widget.
/// Provides `Back / Forward / Up` navigation history, interactive `guikit::AddressBar` breadcrumbs,
/// one-click `View As` representation switching (`Visual / Grid / Metadata`), and automatic dispatch
/// to `ContainerInspectorView`, `TensorInspectorView`, `SignalInspectorView`, `ImageInspectorView`,
/// and `DicomInspectorView`.
class InspectorView {
public:
    InspectorView() = default;
    ~InspectorView() noexcept = default;

    InspectorView(const InspectorView&) = delete;
    InspectorView& operator=(const InspectorView&) = delete;

    /// Opens `rootUri` (e.g. a file path or in-memory dataset key) at optional `path`.
    void OpenTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path = {});
    void Clear() noexcept;

    [[nodiscard]] bool HasTarget() const noexcept { return !m_rootUri.empty(); }
    [[nodiscard]] keel::StringRef RootUri() const noexcept { return m_rootUri.as_ref(); }
    [[nodiscard]] keel::ArrayRef<InspectStep> Path() const noexcept { return m_path.as_ref(); }

    [[nodiscard]] InspectViewMode ViewMode() const noexcept { return m_viewMode; }
    void SetViewMode(InspectViewMode mode) noexcept { m_viewMode = mode; }

    bool NavigateUp();
    bool NavigateBack();
    bool NavigateForward();

    void Render(
        Context& ui,
        IInspectSource& source,
        const InspectorViewOptions& opts = {}
    );

    [[nodiscard]] const InspectNodeSnapshot& Snapshot() const noexcept { return m_snapshot; }
    [[nodiscard]] ContainerInspectorView& ContainerView() noexcept { return m_containerView; }
    [[nodiscard]] TensorInspectorView& TensorView() noexcept { return m_tensorView; }
    [[nodiscard]] SignalInspectorView& SignalView() noexcept { return m_signalView; }
    [[nodiscard]] ImageInspectorView& ImageView() noexcept { return m_imageView; }
    [[nodiscard]] DicomInspectorView& DicomView() noexcept { return m_dicomView; }

private:
    struct NavEntry {
        keel::String rootUri{};
        keel::Array<InspectStep> path{};

        [[nodiscard]] bool operator==(const NavEntry& other) const noexcept {
            return rootUri == other.rootUri && InspectPathsEqual(path.as_ref(), other.path.as_ref());
        }
    };

    void ApplyTargetInternal(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path, bool pushHistory);
    [[nodiscard]] InspectNodeKind EffectiveViewKind() const noexcept;

    keel::String m_rootUri{};
    keel::Array<InspectStep> m_path{};
    keel::String m_addressInput{};
    keel::Array<NavEntry> m_navStack{};
    keel::usize m_navCursor = 0u;
    InspectViewMode m_viewMode = InspectViewMode::Auto;

    InspectNodeSnapshot m_snapshot{};
    bool m_hasSnapshot = false;
    bool m_pending = false;
    keel::u64 m_syncedGen = 0u;
    keel::String m_syncedKey{};

    ContainerInspectorView m_containerView{};
    TensorInspectorView m_tensorView{};
    SignalInspectorView m_signalView{};
    ImageInspectorView m_imageView{};
    DicomInspectorView m_dicomView{};
};

} // namespace guikit::inspector
