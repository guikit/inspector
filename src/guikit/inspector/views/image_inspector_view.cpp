#include "guikit/inspector/views/image_inspector_view.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"

namespace guikit::inspector {

void ImageInspectorView::ResetForTarget() noexcept {
    m_imgParams = ImageViewParams{};
    m_pageIndex = 0u;
    m_loadedPage = 0xFFFFFFFFu;
    m_plane = InspectImagePlane{};
    m_hasPlane = false;
}

void ImageInspectorView::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectImageMeta& meta
) {
    if (meta.pageCount > 1u) {
        if (tb.Action({
                .icon = Icon::ChevronLeft(),
                .square = true,
                .tooltip = "Previous page / frame",
                .disabled = m_pageIndex == 0u
            }).clicked) {
            if (m_pageIndex > 0u) {
                --m_pageIndex;
            }
        }
        tb.Label(keel::format("Page {} / {}", m_pageIndex + 1u, meta.pageCount).as_ref(), false);
        if (tb.Action({
                .icon = Icon::ChevronRight(),
                .square = true,
                .tooltip = "Next page / frame",
                .disabled = (m_pageIndex + 1u >= meta.pageCount)
            }).clicked) {
            if (m_pageIndex + 1u < meta.pageCount) {
                ++m_pageIndex;
            }
        }
        tb.Separator();
    }

    tb.Toggle(m_showSidebar, {
        .text = "Tone & Histogram",
        .icon = Icon::PanelLeft(),
        .tooltip = "Toggle Histogram, Window/Level, Colormap & Auto-Window sidebar"
    });
}

void ImageInspectorView::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectImageMeta& meta,
    bool showInternalToolbar
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
    } else if (m_syncedGen != gen) {
        m_loadedPage = 0xFFFFFFFFu;
        m_syncedGen = gen;
    }

    if (meta.pageCount > 0u && m_pageIndex >= meta.pageCount) {
        m_pageIndex = meta.pageCount - 1u;
    }

    bool pending = false;
    if (!m_hasPlane || m_loadedPage != m_pageIndex) {
        InspectImagePlane nextPlane{};
        if (source.QueryImagePlane(rootUri, path, m_pageIndex, nextPlane, pending)) {
            m_plane = keel::move(nextPlane);
            m_loadedPage = m_pageIndex;
            m_hasPlane = true;
        }
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar) {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        RenderToolbarControls(tb, meta);
    }

    if (!m_hasPlane) {
        EmptyState(ui, {
            .title = pending ? "Decoding image..." : "No image pixels available",
            .description = meta.formatLabel.as_ref(),
            .icon = Icon::Eye()
        });
        if (pending) {
            ui.RequestRepaint(2);
        }
        return;
    }

    ImageViewOptions ivOpts{};
    ivOpts.showSidebar = m_showSidebar;
    ivOpts.sidebarWidth = 280.0f;
    ivOpts.showTopToolbar = true;
    ivOpts.toolbarSize = UiSize::Sm;
    ivOpts.showStatusBar = true;
    ivOpts.width = SizeMode::Stretch;
    ivOpts.height = SizeMode::Stretch;
    ivOpts.border = {.width = 0.0f};

    ImageView(ui, m_plane.AsImageViewData(), m_imgParams, ivOpts);

    if (pending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
