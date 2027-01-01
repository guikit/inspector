#pragma once

#include "guikit/context.hpp"
#include "guikit/core/sizing.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_text_session.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit::inspector {

class ContainerInspector;
class TensorInspector;
class SignalInspector;
class ImageInspector;
class DicomInspector;
class FigureInspector;
class TextInspector;
class MarkdownInspector;
class HexInspector;

/// Chrome, editing policy, and host-integration options for `DataInspector`.
struct DataInspectorOptions {
    bool showTitleBar = true;
    bool showFullscreenButton = false;
    bool showCloseButton = false;
    bool isFullscreen = false;
    InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable;
    AxisSize width{SizeMode::Stretch};
    AxisSize height{SizeMode::Stretch};
    Border border{.width = 0.0f, .radius = 0.0f};

    keel::ArrayRef<InspectHostAction> hostActions{};
    keel::Function<void(const InspectActionContext& ctx)> onHostAction{};
    keel::Function<void()> onToggleFullscreen{};
    keel::Function<void()> onClose{};
};

/// Unified multi-format Data, Archive, Figure, Signal, Image, DICOM, Markdown, Text & Hex Inspector widget.
/// Provides `Back / Forward / Up` navigation history, interactive `guikit::AddressBar` breadcrumbs,
/// dirty-document save/discard protection, one-click `View As` representation switching, and lazy
/// on-demand instantiation of all 9 domain sub-inspectors.
class DataInspector {
public:
    DataInspector();
    ~DataInspector() noexcept;

    DataInspector(const DataInspector&) = delete;
    DataInspector& operator=(const DataInspector&) = delete;

    /// Immediately opens `rootUri` at optional `path` (resets navigation history and active text session).
    void OpenTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path = {});

    /// Requests navigating to `(rootUri, path)` (prompts Save / Discard / Cancel if `IsDirty()`).
    void RequestTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path = {});

    /// Requests closing the inspector (prompts Save / Discard / Cancel if `IsDirty()`, otherwise returns true immediately).
    bool RequestClose();

    void Clear() noexcept;

    [[nodiscard]] bool HasTarget() const noexcept { return !m_rootUri.empty(); }
    [[nodiscard]] keel::StringRef RootUri() const noexcept { return m_rootUri.as_ref(); }
    [[nodiscard]] keel::ArrayRef<InspectStep> Path() const noexcept { return m_path.as_ref(); }

    [[nodiscard]] InspectViewMode ViewMode() const noexcept { return m_viewMode; }
    void SetViewMode(InspectViewMode mode) noexcept { m_viewMode = mode; }

    [[nodiscard]] bool IsDirty() const noexcept { return m_textSession.IsDirty(); }
    [[nodiscard]] bool HasPendingDirtyPrompt() const noexcept { return m_pendingIntent != PendingIntent::None; }
    void CancelDirtyPrompt() noexcept { m_pendingIntent = PendingIntent::None; }
    bool SaveDirtyChanges(IInspectSource& source);
    void DiscardDirtyChanges() noexcept;

    bool NavigateUp();
    bool NavigateBack();
    bool NavigateForward();

    void Render(
        Context& ui,
        IInspectSource& source,
        const DataInspectorOptions& opts = {}
    );

    void operator()(
        Context& ui,
        IInspectSource& source,
        const DataInspectorOptions& opts = {}
    ) {
        Render(ui, source, opts);
    }

    [[nodiscard]] const InspectNodeSnapshot& Snapshot() const noexcept { return m_snapshot; }
    [[nodiscard]] InspectTextSession& TextSession() noexcept { return m_textSession; }
    [[nodiscard]] const InspectTextSession& TextSession() const noexcept { return m_textSession; }

    void StopSignalPlayback() noexcept { StopSignalPlaybackIfAllocated(); }
    [[nodiscard]] const SignalInspector* SignalIfAllocated() const noexcept { return m_signal.get(); }

    [[nodiscard]] ContainerInspector& Container();
    [[nodiscard]] TensorInspector& Tensor();
    [[nodiscard]] SignalInspector& Signal();
    [[nodiscard]] ImageInspector& Image();
    [[nodiscard]] DicomInspector& Dicom();
    [[nodiscard]] FigureInspector& Figure();
    [[nodiscard]] TextInspector& Text();
    [[nodiscard]] MarkdownInspector& Markdown();
    [[nodiscard]] HexInspector& Hex();

private:
    enum class PendingIntent : keel::u8 {
        None    = 0u,
        Target  = 1u,
        Back    = 2u,
        Forward = 3u,
        Close   = 4u
    };

    struct NavEntry {
        keel::String rootUri{};
        keel::Array<InspectStep> path{};

        [[nodiscard]] bool operator==(const NavEntry& other) const noexcept {
            return rootUri == other.rootUri && InspectPathsEqual(path.as_ref(), other.path.as_ref());
        }
    };

    void ApplyTargetInternal(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path, bool pushHistory);
    void ExecutePendingIntent(const DataInspectorOptions& opts);
    void NavigateRelativeMarkdownLink(keel::StringRef relLink);
    void StopSignalPlaybackIfAllocated() noexcept;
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

    InspectTextSession m_textSession{};
    PendingIntent m_pendingIntent = PendingIntent::None;
    keel::String m_pendingRootUri{};
    keel::Array<InspectStep> m_pendingPath{};

    keel::UniquePtr<ContainerInspector> m_container{};
    keel::UniquePtr<TensorInspector> m_tensor{};
    keel::UniquePtr<SignalInspector> m_signal{};
    keel::UniquePtr<ImageInspector> m_image{};
    keel::UniquePtr<DicomInspector> m_dicom{};
    keel::UniquePtr<FigureInspector> m_figure{};
    keel::UniquePtr<TextInspector> m_text{};
    keel::UniquePtr<MarkdownInspector> m_markdown{};
    keel::UniquePtr<HexInspector> m_hex{};
};

} // namespace guikit::inspector
