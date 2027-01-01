#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/image_view.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Standalone Raster & Scientific Image Inspector widget (`PNG / JPEG / WebP / BMP / multi-page TIFF / GIF`).
/// Wraps `guikit::ImageView` (Zoom/Pan, Histogram, per-channel Window/Level/Gamma, Colormap,
/// Channel filter `RGB / R / G / B / Luma`, Line Profile, high-zoom pixel grid) with multi-page navigation.
class ImageInspector {
public:
    ImageInspector() = default;
    ~ImageInspector() noexcept = default;

    ImageInspector(const ImageInspector&) = delete;
    ImageInspector& operator=(const ImageInspector&) = delete;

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
        bool showInternalToolbar = false
    );

    [[nodiscard]] keel::u32 ActivePage() const noexcept { return m_pageIndex; }
    void SetActivePage(keel::u32 page) noexcept { m_pageIndex = page; }

    [[nodiscard]] bool ShowSidebar() const noexcept { return m_showSidebar; }
    void SetShowSidebar(bool show) noexcept { m_showSidebar = show; }

    [[nodiscard]] const ImageViewParams& ViewParams() const noexcept { return m_imgParams; }

private:
    ImageViewParams m_imgParams{};
    keel::u32 m_pageIndex = 0u;
    bool m_showSidebar = false;

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::u32 m_loadedPage = 0xFFFFFFFFu;
    InspectImagePlane m_plane{};
    bool m_hasPlane = false;
};

} // namespace guikit::inspector
