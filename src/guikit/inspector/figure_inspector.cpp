#include "guikit/inspector/figure_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"

namespace guikit::inspector {

void FigureInspector::ResetForTarget() noexcept {
    m_host.ClearAll();
    m_explorer.Clear();
    m_loaded = false;
}

void FigureInspector::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectFigureMeta& meta
) {
    if (meta.figureCount > 1u) {
        const bool isOverview = m_explorer.IsOverview();
        if (tb.Action({
                .text = keel::format("All Figures ({})", meta.figureCount).as_ref(),
                .icon = Icon::Table(),
                .active = isOverview,
                .tooltip = "Switch to multi-figure overview gallery"
            }).clicked) {
            m_explorer.OpenOverview();
        }
    }
}

void FigureInspector::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectFigureMeta& meta,
    bool showInternalToolbar
) {
    keel::discard(showInternalToolbar);

    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key || m_syncedGen != gen) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
    }

    bool pending = false;
    if (!m_loaded) {
        keel::Array<guikit::plot::FigureDocument> figs{};
        if (source.QueryFigureDocument(rootUri, path, figs, pending)) {
            m_host.ClearAll();
            keel::i32 firstId = -1;
            for (keel::usize i = 0u; i < figs.size(); ++i) {
                guikit::plot::FigureDocument& slot = m_host.AddFigure(figs[i].name.as_ref());
                const keel::i32 assignedId = slot.figNodeId;
                const keel::i32 origNum = figs[i].figNumber > 0 ? figs[i].figNumber : slot.figNumber;
                slot = keel::move(figs[i]);
                slot.figNodeId = assignedId;
                slot.figNumber = origNum;
                slot.CaptureBaselineIfNeeded();
                slot.TouchGeneration();
                if (firstId < 0) {
                    firstId = assignedId;
                }
            }
            if (figs.size() > 1u) {
                m_explorer.OpenOverview();
            } else if (firstId >= 0) {
                m_host.SetActiveFigure(firstId);
                m_explorer.OpenFigure(firstId);
            }
            m_loaded = true;
        }
    }

    if (!m_loaded) {
        EmptyState(ui, {
            .title = pending ? "Decoding MATLAB .fig hierarchy..." : "No figure scene available",
            .description = meta.schemaLabel.empty() ? rootUri : meta.schemaLabel.as_ref(),
            .icon = Icon::LineChart()
        });
        if (pending) {
            ui.RequestRepaint(2);
        }
        return;
    }

    guikit::plot::FiguresExplorerOptions expOpts{};
    expOpts.showTitleBar = false;
    expOpts.showNewFigureButton = false;
    expOpts.showClearButton = false;
    expOpts.allowCloseFigure = false;
    expOpts.rootLabel = "Figures";
    expOpts.width = SizeMode::Stretch;
    expOpts.height = SizeMode::Stretch;
    expOpts.border = {.width = 0.0f, .radius = 0.0f};

    m_explorer.Render(ui, m_host, expOpts);
}

} // namespace guikit::inspector
