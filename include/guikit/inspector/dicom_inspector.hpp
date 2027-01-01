#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/image_view.hpp"
#include "guikit/views/table.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Standalone Medical & Industrial DICOM Inspector widget.
/// Provides 3D multi-slice scrubbing, calibrated Hounsfield Unit (`HU`) Window/Level presets
/// (*DICOM Header*, *Auto*, *Brain*, *Lung*, *Bone*, *Abdomen*), physical `mm` spacing telemetry,
/// `guikit::ImageView` radiograph viewport, and a collapsible searchable DICOM `(gggg,eeee)` tag drawer.
class DicomInspector {
public:
    DicomInspector() = default;
    ~DicomInspector() noexcept = default;

    DicomInspector(const DicomInspector&) = delete;
    DicomInspector& operator=(const DicomInspector&) = delete;

    void ResetForTarget() noexcept;

    void RenderToolbarControls(
        ToolbarScope& tb,
        const InspectImageMeta& meta
    );

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectImageMeta& meta,
        keel::ArrayRef<InspectAttribute> dicomTags,
        bool showInternalToolbar = false
    );

    [[nodiscard]] keel::u32 ActiveSlice() const noexcept { return m_sliceIndex; }
    void SetActiveSlice(keel::u32 slice) noexcept { m_sliceIndex = slice; }

    void ApplyWindowLevel(keel::f32 windowWidth, keel::f32 windowCenter) noexcept;

    [[nodiscard]] bool ShowToneSidebar() const noexcept { return m_showToneSidebar; }
    void SetShowToneSidebar(bool show) noexcept { m_showToneSidebar = show; }

    [[nodiscard]] bool ShowTagsPanel() const noexcept { return m_showTagsPanel; }
    void SetShowTagsPanel(bool show) noexcept { m_showTagsPanel = show; }

    void OpenFind() noexcept {
        m_showTagsPanel = true;
        m_tagFilterOpen = true;
        m_pendingTagFilterFocus = true;
    }
    [[nodiscard]] bool IsFindOpen() const noexcept { return m_tagFilterOpen; }

    [[nodiscard]] const ImageViewParams& ViewParams() const noexcept { return m_imgParams; }

private:
    ImageViewParams m_imgParams{};
    keel::u32 m_sliceIndex = 0u;
    bool m_showToneSidebar = false;
    bool m_showTagsPanel = true;
    bool m_tagFilterOpen = false;
    bool m_pendingTagFilterFocus = false;
    bool m_windowInitializedForTarget = false;
    keel::f32 m_tagsSplitRatio = 0.64f;
    keel::String m_tagFilter{};
    keel::i32 m_selectedTagRow = -1;

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::u32 m_loadedSlice = 0xFFFFFFFFu;
    InspectImagePlane m_plane{};
    bool m_hasPlane = false;
};

} // namespace guikit::inspector
