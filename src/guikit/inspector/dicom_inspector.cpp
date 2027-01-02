#include "guikit/inspector/dicom_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/format.h"

namespace guikit::inspector {

namespace {

char DicomLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? keel::as<char>(c - 'A' + 'a') : c;
}

bool DicomContains(keel::StringRef hay, keel::StringRef needle) noexcept {
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    const keel::usize lim = hay.size() - needle.size();
    for (keel::usize i = 0u; i <= lim; ++i) {
        bool ok = true;
        for (keel::usize j = 0u; j < needle.size(); ++j) {
            if (DicomLower(hay[i + j]) != DicomLower(needle[j])) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

} // namespace

void DicomInspector::ResetForTarget() noexcept {
    m_imgParams = ImageViewParams{};
    m_sliceIndex = 0u;
    m_windowInitializedForTarget = false;
    m_pendingTagFilterFocus = false;
    m_tagFilter.clear();
    m_loadedSlice = 0xFFFFFFFFu;
    m_plane = InspectImagePlane{};
    m_hasPlane = false;
    m_selectedTagRow = -1;
}

void DicomInspector::ApplyWindowLevel(keel::f32 windowWidth, keel::f32 windowCenter) noexcept {
    const keel::f32 ww = windowWidth > 1.0e-3f ? windowWidth : 1.0f;
    m_imgParams.initialized = true;
    m_imgParams.autoStrength = AutoWindowStrength::Off;
    m_imgParams.channels[0].window = ww;
    m_imgParams.channels[0].level = windowCenter;
    m_imgParams.channels[0].gamma = 1.0f;
}

void DicomInspector::RenderToolbarControls(
    ToolbarScope& tb,
    const InspectImageMeta& meta
) {
    if (!meta.presets.empty()) {
        tb.Separator();
        for (keel::usize i = 0u; i < meta.presets.size(); ++i) {
            const auto& p = meta.presets[i];
            if (tb.Action({
                    .text = p.label.as_ref(),
                    .tooltip = keel::format(
                        "W: {:.0f}  L: {:.0f} {}",
                        keel::as<keel::f64>(p.windowWidth),
                        keel::as<keel::f64>(p.windowCenter),
                        meta.unitLabel.as_ref()
                    ).as_ref()
                }).clicked) {
                ApplyWindowLevel(p.windowWidth, p.windowCenter);
            }
        }
    }

    tb.Separator();
    tb.Toggle(m_showTagsPanel, {
        .icon = Icon::PanelRight(),
        .square = true,
        .tooltip = "Toggle searchable DICOM (gggg,eeee) dataset sidebar"
    });
}

void DicomInspector::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectImageMeta& meta,
    keel::ArrayRef<InspectAttribute> dicomTags,
    bool showInternalToolbar
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
        if (meta.pageCount > 1u) {
            m_sliceIndex = meta.pageCount / 2u;
        }
    } else if (m_syncedGen != gen) {
        m_loadedSlice = 0xFFFFFFFFu;
        m_syncedGen = gen;
    }

    if (meta.pageCount > 0u && m_sliceIndex >= meta.pageCount) {
        m_sliceIndex = meta.pageCount - 1u;
    }

    bool pending = false;
    if (!m_hasPlane || m_loadedSlice != m_sliceIndex) {
        InspectImagePlane nextPlane{};
        if (source.QueryImagePlane(rootUri, path, m_sliceIndex, nextPlane, pending)) {
            m_plane = keel::move(nextPlane);
            m_loadedSlice = m_sliceIndex;
            m_hasPlane = true;

            if (!m_windowInitializedForTarget) {
                m_windowInitializedForTarget = true;
                if (meta.hasDefaultWindow && meta.defaultWindowWidth > 0.0f) {
                    ApplyWindowLevel(meta.defaultWindowWidth, meta.defaultWindowCenter);
                }
            }
        }
    }

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    {
        auto strip = Row(ui, {
            .gap = 12.0f,
            .padding = Padding::Symmetric(10.0f, 5.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(strip);

        Tag(ui, meta.modality.empty() ? keel::StringRef("DICOM") : meta.modality.as_ref(), {
            .size = UiSize::Sm,
            .variant = UiVariant::Info
        });

        if (!meta.patientName.empty()) {
            Text(ui, ui.Format("Patient: {}", meta.patientName.as_ref()), {
                .role = TextRole::LabelSmall
            });
        }
        if (!meta.studyDescription.empty()) {
            Text(ui, meta.studyDescription.as_ref(), {
                .role = TextRole::LabelSmall,
                .variant = UiVariant::Muted
            });
        }
        if (meta.pixelSpacingRowMm > 0.0 && meta.pixelSpacingColMm > 0.0) {
            if (meta.sliceThicknessMm > 0.0) {
                Text(ui, ui.Format(
                    "Voxel: {:.2f} x {:.2f} x {:.2f} mm",
                    meta.pixelSpacingColMm,
                    meta.pixelSpacingRowMm,
                    meta.sliceThicknessMm
                ), {.role = TextRole::CodeSmall, .variant = UiVariant::Muted});
            } else {
                Text(ui, ui.Format(
                    "Pixel: {:.2f} x {:.2f} mm",
                    meta.pixelSpacingColMm,
                    meta.pixelSpacingRowMm
                ), {.role = TextRole::CodeSmall, .variant = UiVariant::Muted});
            }
        }

        Spacer(ui);

        if (meta.pageCount > 1u) {
            if (Button(ui, "", {
                    .icon = Icon::ChevronLeft(),
                    .disabled = m_sliceIndex == 0u,
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked && m_sliceIndex > 0u) {
                --m_sliceIndex;
            }
            keel::f32 sliceF = keel::as<keel::f32>(m_sliceIndex + 1u);
            if (Slider(ui, sliceF, 1.0f, keel::as<keel::f32>(meta.pageCount), {
                    .step = 1.0f,
                    .size = UiSize::Sm,
                    .width = AxisSize::Fixed(180.0f)
                }).changed) {
                const keel::i32 nextIdx = keel::as<keel::i32>(sliceF + 0.5f) - 1;
                m_sliceIndex = nextIdx < 0
                    ? 0u
                    : (keel::as<keel::u32>(nextIdx) >= meta.pageCount ? (meta.pageCount - 1u) : keel::as<keel::u32>(nextIdx));
            }
            if (Button(ui, "", {
                    .icon = Icon::ChevronRight(),
                    .disabled = (m_sliceIndex + 1u >= meta.pageCount),
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked && (m_sliceIndex + 1u < meta.pageCount)) {
                ++m_sliceIndex;
            }
            Text(ui, ui.Format("Slice {} / {}", m_sliceIndex + 1u, meta.pageCount), {
                .role = TextRole::CodeSmall
            });
        }
    }

    auto dicomToolbarSlot = [&](ToolbarScope& tb) {
        if (showInternalToolbar) {
            RenderToolbarControls(tb, meta);
        }
    };

    auto renderRadiograph = [&]() {
        if (!m_hasPlane) {
            if (showInternalToolbar) {
                auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
                RenderToolbarControls(tb, meta);
            }
            EmptyState(ui, {
                .title = pending ? "Decoding DICOM slice..." : "No pixel data in DICOM dataset",
                .description = "Inspect DICOM tags on the right",
                .icon = Icon::Eye()
            });
            return;
        }
        bool collapsed = !m_showToneSidebar;
        ImageViewOptions ivOpts{};
        ivOpts.showSidebar = true;
        ivOpts.sidebarCollapsible = true;
        ivOpts.sidebarInitiallyCollapsed = collapsed;
        ivOpts.sidebarCollapsed = &collapsed;
        ivOpts.sidebarWidth = 268.0f;
        ivOpts.showTopToolbar = true;
        ivOpts.toolbarSize = UiSize::Sm;
        ivOpts.extraToolbarControls = dicomToolbarSlot;
        ivOpts.showStatusBar = true;
        ivOpts.width = SizeMode::Stretch;
        ivOpts.height = SizeMode::Stretch;
        ivOpts.border = {.width = 0.0f};
        ImageView(ui, m_plane.AsImageViewData(), m_imgParams, ivOpts);
        m_showToneSidebar = !collapsed;
    };

    auto renderTagsDrawer = [&]() {
        const FindBarMode effFindMode = ResolveFindBarMode(FindBarMode::Auto, ui.GetZone());
        const FindBarPosition effFindPos = ResolveFindBarPosition(FindBarPosition::Auto, ui.GetZone());
        const bool persistentFind = (effFindMode == FindBarMode::PersistentBar);
        const bool isOverlayMode = (effFindMode == FindBarMode::Overlay);
        const bool isBottomBar = !isOverlayMode && IsFindBarBottom(effFindPos);
        if (persistentFind) {
            m_tagFilterOpen = true;
        }
        if (ui.ConsumeAction(KeyAction::Find)) {
            m_tagFilterOpen = true;
            m_pendingTagFilterFocus = true;
        }

        auto col = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
        keel::discard(col);

        auto renderTagFilterBar = [&]() {
            if (!m_tagFilterOpen) {
                return;
            }
            const bool reqFocus = m_pendingTagFilterFocus;
            m_pendingTagFilterFocus = false;

            auto evalStatus = [&](bool /*qChanged*/, keel::i32 /*clickedToggle*/) -> FindBarStatus {
                const keel::StringRef qNow = m_tagFilter.as_ref().trim();
                keel::usize matchN = 0u;
                if (qNow.empty()) {
                    matchN = dicomTags.size();
                } else {
                    for (keel::usize i = 0u; i < dicomTags.size(); ++i) {
                        const auto& t = dicomTags[i];
                        if (DicomContains(t.tagText.as_ref(), qNow) ||
                            DicomContains(t.key.as_ref(), qNow) ||
                            DicomContains(t.valueText.as_ref(), qNow)) {
                            ++matchN;
                        }
                    }
                }
                const UiVariant v = (!qNow.empty() && matchN == 0u) ? UiVariant::Danger : UiVariant::Secondary;
                return FindBarStatus{
                    .text = ui.Format("{}/{}", matchN, dicomTags.size()),
                    .variant = v
                };
            };

            const FindBarResult fb = FindBar(ui, m_tagFilter, {
                .mode = effFindMode,
                .position = effFindPos,
                .inFlowContainer = !isOverlayMode,
                .showNavButtons = false,
                .stretchInputInBar = true,
                .placeholder = "Filter tag (0028,1050), keyword, or value...",
                .evaluateStatus = evalStatus,
                .statusWidthDp = 64.0f,
                .requestFocus = reqFocus,
                .hostMargin = Padding(8.0f, 34.0f, 16.0f, 8.0f),
                .size = UiSize::Sm
            });

            if (persistentFind) {
                if (fb.blurRequested) {
                    ui.RequestFocus(Id::Null());
                }
            } else if (fb.closeRequested || ui.ConsumeAction(KeyAction::Cancel)) {
                m_tagFilterOpen = false;
                m_tagFilter.clear();
                FindBarResult fbMut = fb;
                fbMut.DetachFromParent();
                ui.RequestFocus(Id::Null());
                ui.RequestRepaint(2);
            }
        };

        auto tableHost = Box(ui, {
            .direction = FlexDirection::Column,
            .gap = 0.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch,
            .clipChildren = true
        });
        keel::discard(tableHost);

        if (!isOverlayMode && !isBottomBar) {
            renderTagFilterBar();
        }

        const keel::StringRef q = m_tagFilterOpen ? m_tagFilter.as_ref().trim() : keel::StringRef{};
        keel::Array<keel::usize> filtered{};
        filtered.reserve(dicomTags.size());
        for (keel::usize i = 0u; i < dicomTags.size(); ++i) {
            const auto& t = dicomTags[i];
            if (q.empty() ||
                DicomContains(t.tagText.as_ref(), q) ||
                DicomContains(t.key.as_ref(), q) ||
                DicomContains(t.valueText.as_ref(), q)) {
                filtered.push_back(i);
            }
        }

        TableColumn cols[4] = {
            {.title = "Tag",     .width = 92.0f,  .minWidth = 78.0f},
            {.title = "Keyword", .width = 160.0f, .minWidth = 100.0f},
            {.title = "VR",      .width = 44.0f,  .minWidth = 38.0f},
            {.title = "Value",   .flex = 1.0f,    .minWidth = 120.0f}
        };
        {
            auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 4u), {
                .totalRows = filtered.size(),
                .selectedRow = m_selectedTagRow,
                .emptyText = "No matching DICOM tags",
                .size = UiSize::Sm,
                .width = SizeMode::Stretch,
                .height = SizeMode::Stretch,
                .border = {.width = 0.0f}
            });
            while (auto row = tbl.NextRow()) {
                const auto& t = dicomTags[filtered[row.Index()]];
                tbl.TextCell(t.tagText.as_ref());
                tbl.TextCell(t.key.as_ref());
                tbl.TextCell(t.vrText.as_ref());
                tbl.TextCell(t.valueText.as_ref());
                if (row.DoubleClicked()) {
                    ui.SetClipboardText(t.valueText.as_ref());
                }
            }
        }

        if (isOverlayMode || isBottomBar) {
            renderTagFilterBar();
        }
    };

    if (m_showTagsPanel) {
        auto split = SplitView(ui, m_tagsSplitRatio, {
            .orientation = Orientation::Horizontal,
            .minRatio = 0.25f,
            .maxRatio = 0.85f,
            .minFirstSize = 240.0f,
            .minSecondSize = 220.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch
        });
        {
            auto left = split.First();
            keel::discard(left);
            renderRadiograph();
        }
        {
            auto right = split.Second();
            keel::discard(right);
            renderTagsDrawer();
        }
    } else {
        renderRadiograph();
    }

    if (pending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
