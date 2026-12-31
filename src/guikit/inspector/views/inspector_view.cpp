#include "guikit/inspector/views/inspector_view.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"
#include "keel/fs.h"

namespace guikit::inspector {

namespace {

keel::String BuildDisplayPathText(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    keel::String out = keel::String::from(keel::path_basename(rootUri));
    if (out.empty()) {
        out = keel::String::from(rootUri);
    }
    for (keel::usize i = 0u; i < path.size(); ++i) {
        if (path[i].kind == InspectStepKind::Child) {
            out.push_back('/');
            out.append(path[i].name.as_ref());
        } else {
            out.append(keel::format("[{}]", path[i].index + 1u).as_ref());
        }
    }
    return out;
}

} // namespace

void InspectorView::OpenTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    m_navStack.clear();
    m_navCursor = 0u;
    ApplyTargetInternal(rootUri, path, true);
}

void InspectorView::Clear() noexcept {
    m_signalView.StopPlayback();
    m_rootUri.clear();
    m_path.clear();
    m_addressInput.clear();
    m_navStack.clear();
    m_navCursor = 0u;
    m_viewMode = InspectViewMode::Auto;
    m_snapshot = InspectNodeSnapshot{};
    m_hasSnapshot = false;
    m_pending = false;
    m_syncedGen = 0u;
    m_syncedKey.clear();
}

void InspectorView::ApplyTargetInternal(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    bool pushHistory
) {
    m_signalView.StopPlayback();
    m_rootUri = keel::String::from(rootUri);
    m_path = CloneInspectPath(path);
    m_addressInput = BuildDisplayPathText(m_rootUri.as_ref(), m_path.as_ref());
    m_viewMode = InspectViewMode::Auto;
    m_hasSnapshot = false;
    m_syncedKey.clear();

    m_containerView.ResetForTarget();
    m_tensorView.ResetForTarget();
    m_signalView.ResetForTarget();
    m_imageView.ResetForTarget();
    m_dicomView.ResetForTarget();

    if (pushHistory && !m_rootUri.empty()) {
        NavEntry entry{};
        entry.rootUri = m_rootUri.clone();
        entry.path = CloneInspectPath(m_path.as_ref());
        if (!m_navStack.empty() && m_navStack[m_navCursor] == entry) {
            return;
        }
        while (m_navStack.size() > m_navCursor + 1u) {
            m_navStack.pop_back();
        }
        if (m_navStack.size() >= 64u) {
            m_navStack.erase(0u);
        }
        m_navStack.push_back(keel::move(entry));
        m_navCursor = m_navStack.size() - 1u;
    }
}

bool InspectorView::NavigateUp() {
    if (m_path.empty()) {
        return false;
    }
    keel::Array<InspectStep> parent = CloneInspectPath(m_path.as_ref().slice(0u, m_path.size() - 1u));
    const keel::String root = m_rootUri.clone();
    ApplyTargetInternal(root.as_ref(), parent.as_ref(), true);
    return true;
}

bool InspectorView::NavigateBack() {
    if (m_navStack.empty() || m_navCursor == 0u) {
        return false;
    }
    --m_navCursor;
    const keel::String root = m_navStack[m_navCursor].rootUri.clone();
    const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
    ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
    return true;
}

bool InspectorView::NavigateForward() {
    if (m_navStack.empty() || (m_navCursor + 1u) >= m_navStack.size()) {
        return false;
    }
    ++m_navCursor;
    const keel::String root = m_navStack[m_navCursor].rootUri.clone();
    const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
    ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
    return true;
}

InspectNodeKind InspectorView::EffectiveViewKind() const noexcept {
    switch (m_viewMode) {
        case InspectViewMode::Container:
            if (m_snapshot.canViewAsContainer) return InspectNodeKind::Container;
            break;
        case InspectViewMode::Tensor:
            if (m_snapshot.canViewAsTensor) return InspectNodeKind::Tensor;
            break;
        case InspectViewMode::Signal:
            if (m_snapshot.canViewAsSignal) return InspectNodeKind::Signal;
            break;
        case InspectViewMode::Image:
            if (m_snapshot.canViewAsImage) return InspectNodeKind::Image;
            break;
        case InspectViewMode::Dicom:
            if (m_snapshot.canViewAsDicom) return InspectNodeKind::Dicom;
            break;
        case InspectViewMode::Auto:
            break;
    }
    return m_snapshot.kind;
}

void InspectorView::Render(
    Context& ui,
    IInspectSource& source,
    const InspectorViewOptions& opts
) {
    if (source.Pump()) {
        ui.InvalidateAll();
    }

    auto frame = Box(ui, {
        .direction = FlexDirection::Column,
        .gap = 0.0f,
        .width = opts.width,
        .height = opts.height,
        .background = StateColor::FromColor(ui.GetThemePalette().surface),
        .border = opts.border,
        .clipChildren = true
    });
    keel::discard(frame);

    if (!HasTarget()) {
        EmptyState(ui, {
            .title = "No dataset or file selected",
            .description = "Open a MAT, HDF5, Audio, Image, DICOM, or CSV/XLS file to inspect",
            .icon = Icon::Search()
        });
        return;
    }

    keel::String curKey = FormatInspectPathKey(m_rootUri.as_ref(), m_path.as_ref());
    const keel::u64 gen = source.Generation();
    if (!m_hasSnapshot || m_syncedKey != curKey || m_syncedGen != gen) {
        InspectNodeSnapshot nextSnap{};
        bool pending = false;
        if (source.QueryNode(m_rootUri.as_ref(), m_path.as_ref(), nextSnap, pending)) {
            m_snapshot = keel::move(nextSnap);
            m_hasSnapshot = true;
            m_pending = false;
            m_syncedKey = keel::move(curKey);
            m_syncedGen = gen;
        } else {
            m_pending = pending;
            if (!pending) {
                m_snapshot = keel::move(nextSnap);
                m_hasSnapshot = true;
                m_syncedKey = keel::move(curKey);
                m_syncedGen = gen;
            }
        }
    }

    auto renderHostAndWindowActions = [&]() {
        for (keel::usize i = 0u; i < opts.hostActions.size(); ++i) {
            const auto& act = opts.hostActions[i];
            if (Button(ui, act.label.as_ref(), {
                    .tooltip = act.tooltip.as_ref(),
                    .size = UiSize::Sm,
                    .style = act.primary ? ButtonStyle::Solid : ButtonStyle::Soft,
                    .variant = act.primary ? UiVariant::Primary : UiVariant::Default
                }).clicked && opts.onHostAction) {
                InspectActionContext actx{};
                actx.actionId = act.id.as_ref();
                actx.rootUri = m_rootUri.as_ref();
                actx.path = m_path.as_ref();
                actx.nodeKind = EffectiveViewKind();
                const auto& sel = m_signalView.Selection();
                if (sel.active && sel.DurationSec() > 0.0) {
                    actx.hasSignalSelection = true;
                    actx.selectionStartSec = sel.MinTimeSec();
                    actx.selectionEndSec = sel.MaxTimeSec();
                }
                actx.activePageOrSlice = (actx.nodeKind == InspectNodeKind::Dicom)
                    ? m_dicomView.ActiveSlice()
                    : m_imageView.ActivePage();
                opts.onHostAction(actx);
            }
        }

        if (opts.showFullscreenButton) {
            if (Button(ui, "", {
                    .icon = opts.isFullscreen ? Icon::Collapse() : Icon::Expand(),
                    .tooltip = opts.isFullscreen ? "Restore modal size" : "Maximize to full window",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked && opts.onToggleFullscreen) {
                opts.onToggleFullscreen();
            }
        }
        if (opts.showCloseButton) {
            if (Button(ui, "", {
                    .icon = Icon::Close(),
                    .tooltip = "Close Inspector (Esc)",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked && opts.onClose) {
                opts.onClose();
            }
        }
    };

    // 1. Optional Top Title & Window Bar
    if (opts.showTitleBar) {
        auto hdr = Row(ui, {
            .gap = 8.0f,
            .padding = Padding::Symmetric(10.0f, 6.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(hdr);

        if (!m_snapshot.formatBadge.empty()) {
            Tag(ui, m_snapshot.formatBadge.as_ref(), {
                .size = UiSize::Sm,
                .variant = UiVariant::Primary
            });
        }
        const keel::StringRef rootBase = keel::path_basename(m_rootUri.as_ref());
        Text(ui, !m_snapshot.title.empty() ? m_snapshot.title.as_ref() : rootBase, {
            .role = TextRole::TitleSmall
        });
        if (!m_snapshot.subtitle.empty()) {
            Text(ui, m_snapshot.subtitle.as_ref(), {
                .role = TextRole::LabelSmall,
                .variant = UiVariant::Muted
            });
        }

        Spacer(ui);
        renderHostAndWindowActions();
    }

    // 2. Navigation Bar (`Back / Forward / Up` + `AddressBar` breadcrumbs + `View As` switcher)
    keel::Optional<keel::usize> pendingTrimDepth{};
    {
        auto navRow = Row(ui, {
            .gap = 6.0f,
            .padding = Padding::Symmetric(8.0f, 5.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(navRow);

        const bool canBack = !m_navStack.empty() && m_navCursor > 0u;
        const bool canFwd = !m_navStack.empty() && (m_navCursor + 1u) < m_navStack.size();

        if (Button(ui, "", {
                .icon = Icon::ArrowLeft(),
                .tooltip = "Back",
                .disabled = !canBack,
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            NavigateBack();
        }
        if (Button(ui, "", {
                .icon = Icon::ArrowRight(),
                .tooltip = "Forward",
                .disabled = !canFwd,
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            NavigateForward();
        }
        if (Button(ui, "", {
                .icon = Icon::ArrowUp(),
                .tooltip = "Up to parent container",
                .disabled = m_path.empty(),
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            NavigateUp();
        }

        keel::Array<AddressBarSegment> segments{};
        segments.reserve(m_path.size() + 1u);
        const keel::StringRef rootBase = keel::path_basename(m_rootUri.as_ref());
        segments.push_back(AddressBarSegment{
            .text = rootBase.empty() ? m_rootUri.as_ref() : rootBase,
            .icon = Icon::Folder()
        });
        for (keel::usize i = 0u; i < m_path.size(); ++i) {
            if (m_path[i].kind == InspectStepKind::Child) {
                segments.push_back(AddressBarSegment{.text = m_path[i].name.as_ref()});
            } else {
                const keel::StringRef idxLbl = ui.Format("[{}]", m_path[i].index + 1u);
                segments.push_back(AddressBarSegment{.text = idxLbl});
            }
        }

        const AddressBarResult addrRes = AddressBar(
            ui,
            m_addressInput,
            segments.as_ref(),
            keel::ArrayRef<AddressBarHistoryItem>{},
            AddressBarCallbacks{},
            AddressBarOptions{
                .editable = false,
                .size = UiSize::Sm,
                .width = SizeMode::Stretch
            }
        );
        if (addrRes.clickedSegment.has_value()) {
            const keel::usize segIdx = addrRes.clickedSegment.value();
            if (segIdx < m_path.size()) {
                pendingTrimDepth = segIdx;
            }
        }

        const keel::u32 viewChoices =
            (m_snapshot.canViewAsDicom ? 1u : 0u) +
            (m_snapshot.canViewAsImage && !m_snapshot.canViewAsDicom ? 1u : 0u) +
            (m_snapshot.canViewAsSignal ? 1u : 0u) +
            (m_snapshot.canViewAsTensor ? 1u : 0u) +
            (m_snapshot.canViewAsContainer ? 1u : 0u);

        if (m_hasSnapshot && m_snapshot.ok && viewChoices >= 2u) {
            const InspectNodeKind eff = EffectiveViewKind();
            auto viewBtn = [&](InspectNodeKind k, InspectViewMode vm, keel::StringRef lbl) {
                const bool active = (eff == k);
                if (Button(ui, lbl, {
                        .size = UiSize::Sm,
                        .style = active ? ButtonStyle::Soft : ButtonStyle::Ghost,
                        .variant = active ? UiVariant::Primary : UiVariant::Default
                    }).clicked) {
                    m_viewMode = vm;
                    if (k != InspectNodeKind::Signal) {
                        m_signalView.StopPlayback();
                    }
                }
            };
            if (m_snapshot.canViewAsDicom) {
                viewBtn(InspectNodeKind::Dicom, InspectViewMode::Dicom, "DICOM");
            } else if (m_snapshot.canViewAsImage) {
                viewBtn(InspectNodeKind::Image, InspectViewMode::Image, "Image");
            }
            if (m_snapshot.canViewAsSignal) {
                viewBtn(InspectNodeKind::Signal, InspectViewMode::Signal, "Signal");
            }
            if (m_snapshot.canViewAsTensor) {
                viewBtn(
                    InspectNodeKind::Tensor,
                    InspectViewMode::Tensor,
                    m_snapshot.kind == InspectNodeKind::Table ? "Table" : "Grid"
                );
            }
            if (m_snapshot.canViewAsContainer) {
                viewBtn(
                    InspectNodeKind::Container,
                    InspectViewMode::Container,
                    m_snapshot.children.empty() ? "Metadata" : "Items"
                );
            }
        }

        if (!opts.showTitleBar) {
            renderHostAndWindowActions();
        }
    }

    if (pendingTrimDepth.has_value()) {
        const keel::usize d = pendingTrimDepth.value();
        keel::Array<InspectStep> trimmed = CloneInspectPath(m_path.as_ref().slice(0u, d));
        const keel::String root = m_rootUri.clone();
        ApplyTargetInternal(root.as_ref(), trimmed.as_ref(), true);
        return;
    }

    Separator(ui);

    // 3. Active View Dispatch
    if (m_pending && !m_hasSnapshot) {
        EmptyState(ui, {
            .title = "Loading dataset...",
            .description = m_rootUri.as_ref(),
            .icon = Icon::Refresh()
        });
        ui.RequestRepaint(2);
        return;
    }

    if (!m_snapshot.ok) {
        EmptyState(ui, {
            .title = "Cannot inspect target",
            .description = m_snapshot.errorMsg.empty()
                ? keel::StringRef("Unsupported or unreadable file")
                : m_snapshot.errorMsg.as_ref(),
            .icon = Icon::Warning()
        });
        return;
    }

    const InspectNodeKind effKind = EffectiveViewKind();
    switch (effKind) {
        case InspectNodeKind::Container: {
            keel::Optional<InspectStep> drillStep{};
            m_containerView.Render(
                ui,
                m_snapshot,
                [&](const InspectStep& step) { drillStep = step.Clone(); },
                true
            );
            if (drillStep.has_value()) {
                keel::Array<InspectStep> nextPath = CloneInspectPath(m_path.as_ref());
                nextPath.push_back(drillStep.value().Clone());
                const keel::String root = m_rootUri.clone();
                ApplyTargetInternal(root.as_ref(), nextPath.as_ref(), true);
            }
            break;
        }
        case InspectNodeKind::Tensor:
        case InspectNodeKind::Table:
            m_tensorView.Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.tensor,
                true
            );
            break;
        case InspectNodeKind::Signal:
            m_signalView.Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.signal,
                true
            );
            break;
        case InspectNodeKind::Image:
            m_imageView.Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.image,
                true
            );
            break;
        case InspectNodeKind::Dicom:
            m_dicomView.Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.image,
                m_snapshot.attributes.as_ref(),
                true
            );
            break;
    }
}

} // namespace guikit::inspector
