#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/plot/figures_explorer.hpp"
#include "guikit/plot/in_memory_figure_host.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Scientific Figure Inspector widget for MATLAB `.fig` files (`hgS_070000` HG1 & `hgM_070000` HG2)
/// and in-memory `guikit::plot::FigureDocument` datasets.
/// Hosts `guikit::plot::FiguresExplorer` + `InMemoryFigureHost` providing 60+ FPS Pan/Zoom/BoxZoom,
/// 3D Orbit, DataTips, multi-subplot focus, multi-figure gallery overview, Colormap/Theme switching,
/// and vector SVG / raster PNG export.
class FigureInspector {
public:
    FigureInspector() = default;
    ~FigureInspector() noexcept = default;

    FigureInspector(const FigureInspector&) = delete;
    FigureInspector& operator=(const FigureInspector&) = delete;

    void ResetForTarget() noexcept;

    void RenderToolbarControls(
        ToolbarScope& tb,
        const InspectFigureMeta& meta
    );

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectFigureMeta& meta,
        bool showInternalToolbar = false
    );

    [[nodiscard]] guikit::plot::FiguresExplorer& Explorer() noexcept { return m_explorer; }
    [[nodiscard]] const guikit::plot::FiguresExplorer& Explorer() const noexcept { return m_explorer; }

    [[nodiscard]] guikit::plot::InMemoryFigureHost& FigureHost() noexcept { return m_host; }
    [[nodiscard]] const guikit::plot::InMemoryFigureHost& FigureHost() const noexcept { return m_host; }

private:
    guikit::plot::InMemoryFigureHost m_host{};
    guikit::plot::FiguresExplorer m_explorer{};
    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    bool m_loaded = false;
};

} // namespace guikit::inspector
