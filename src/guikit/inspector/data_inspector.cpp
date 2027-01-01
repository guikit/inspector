#include "guikit/inspector/data_inspector.hpp"

#include "guikit/core.hpp"
#include "guikit/inspector/container_inspector.hpp"
#include "guikit/inspector/dicom_inspector.hpp"
#include "guikit/inspector/figure_inspector.hpp"
#include "guikit/inspector/hex_inspector.hpp"
#include "guikit/inspector/image_inspector.hpp"
#include "guikit/inspector/markdown_inspector.hpp"
#include "guikit/inspector/signal_inspector.hpp"
#include "guikit/inspector/tensor_inspector.hpp"
#include "guikit/inspector/text_inspector.hpp"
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

keel::StringRef StripLinkFragment(keel::StringRef link) noexcept {
    for (keel::usize i = 0u; i < link.size(); ++i) {
        if (link[i] == '#' || link[i] == '?') {
            return link.substr(0u, i);
        }
    }
    return link;
}

} // namespace

DataInspector::DataInspector() = default;
DataInspector::~DataInspector() noexcept {
    StopSignalPlaybackIfAllocated();
}

ContainerInspector& DataInspector::Container() {
    if (!m_container) m_container = keel::make_unique<ContainerInspector>();
    return *m_container;
}

TensorInspector& DataInspector::Tensor() {
    if (!m_tensor) m_tensor = keel::make_unique<TensorInspector>();
    return *m_tensor;
}

SignalInspector& DataInspector::Signal() {
    if (!m_signal) m_signal = keel::make_unique<SignalInspector>();
    return *m_signal;
}

ImageInspector& DataInspector::Image() {
    if (!m_image) m_image = keel::make_unique<ImageInspector>();
    return *m_image;
}

DicomInspector& DataInspector::Dicom() {
    if (!m_dicom) m_dicom = keel::make_unique<DicomInspector>();
    return *m_dicom;
}

FigureInspector& DataInspector::Figure() {
    if (!m_figure) m_figure = keel::make_unique<FigureInspector>();
    return *m_figure;
}

TextInspector& DataInspector::Text() {
    if (!m_text) m_text = keel::make_unique<TextInspector>();
    return *m_text;
}

MarkdownInspector& DataInspector::Markdown() {
    if (!m_markdown) m_markdown = keel::make_unique<MarkdownInspector>();
    return *m_markdown;
}

HexInspector& DataInspector::Hex() {
    if (!m_hex) m_hex = keel::make_unique<HexInspector>();
    return *m_hex;
}

void DataInspector::StopSignalPlaybackIfAllocated() noexcept {
    if (m_signal) {
        m_signal->StopPlayback();
    }
}

void DataInspector::OpenTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    m_pendingIntent = PendingIntent::None;
    m_navStack.clear();
    m_navCursor = 0u;
    ApplyTargetInternal(rootUri, path, true);
}

void DataInspector::RequestTarget(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    if (m_rootUri == rootUri && InspectPathsEqual(m_path.as_ref(), path)) {
        return;
    }
    if (IsDirty()) {
        m_pendingIntent = PendingIntent::Target;
        m_pendingRootUri = keel::String::from(rootUri);
        m_pendingPath = CloneInspectPath(path);
        return;
    }
    ApplyTargetInternal(rootUri, path, true);
}

bool DataInspector::RequestClose() {
    if (IsDirty()) {
        m_pendingIntent = PendingIntent::Close;
        return false;
    }
    return true;
}

bool DataInspector::SaveDirtyChanges(IInspectSource& source) {
    return m_textSession.Save(source, m_rootUri.as_ref(), m_path.as_ref());
}

void DataInspector::DiscardDirtyChanges() noexcept {
    m_textSession.DiscardChanges();
}

void DataInspector::Clear() noexcept {
    StopSignalPlaybackIfAllocated();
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
    m_textSession.Reset();
    m_pendingIntent = PendingIntent::None;
    m_pendingRootUri.clear();
    m_pendingPath.clear();
}

void DataInspector::ApplyTargetInternal(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    bool pushHistory
) {
    StopSignalPlaybackIfAllocated();
    m_pendingIntent = PendingIntent::None;
    m_rootUri = keel::String::from(rootUri);
    m_path = CloneInspectPath(path);
    m_addressInput = BuildDisplayPathText(m_rootUri.as_ref(), m_path.as_ref());
    m_viewMode = InspectViewMode::Auto;
    m_hasSnapshot = false;
    m_syncedKey.clear();
    m_textSession.Reset();

    if (m_container) m_container->ResetForTarget();
    if (m_tensor) m_tensor->ResetForTarget();
    if (m_signal) m_signal->ResetForTarget();
    if (m_image) m_image->ResetForTarget();
    if (m_dicom) m_dicom->ResetForTarget();
    if (m_figure) m_figure->ResetForTarget();
    if (m_text) m_text->ResetForTarget();
    if (m_markdown) m_markdown->ResetForTarget();
    if (m_hex) m_hex->ResetForTarget();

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

void DataInspector::ExecutePendingIntent(const DataInspectorOptions& opts) {
    const PendingIntent intent = m_pendingIntent;
    m_pendingIntent = PendingIntent::None;
    switch (intent) {
        case PendingIntent::Target: {
            const keel::String nextRoot = m_pendingRootUri.clone();
            const keel::Array<InspectStep> nextPath = CloneInspectPath(m_pendingPath.as_ref());
            ApplyTargetInternal(nextRoot.as_ref(), nextPath.as_ref(), true);
            break;
        }
        case PendingIntent::Back: {
            if (!m_navStack.empty() && m_navCursor > 0u) {
                --m_navCursor;
                const keel::String root = m_navStack[m_navCursor].rootUri.clone();
                const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
                ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
            }
            break;
        }
        case PendingIntent::Forward: {
            if (!m_navStack.empty() && (m_navCursor + 1u) < m_navStack.size()) {
                ++m_navCursor;
                const keel::String root = m_navStack[m_navCursor].rootUri.clone();
                const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
                ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
            }
            break;
        }
        case PendingIntent::Close:
            if (opts.onClose) {
                opts.onClose();
            }
            break;
        case PendingIntent::None:
            break;
    }
}

bool DataInspector::NavigateUp() {
    if (m_path.empty()) {
        return false;
    }
    keel::Array<InspectStep> parent = CloneInspectPath(m_path.as_ref().slice(0u, m_path.size() - 1u));
    const keel::String root = m_rootUri.clone();
    RequestTarget(root.as_ref(), parent.as_ref());
    return true;
}

bool DataInspector::NavigateBack() {
    if (m_navStack.empty() || m_navCursor == 0u) {
        return false;
    }
    if (IsDirty()) {
        m_pendingIntent = PendingIntent::Back;
        return false;
    }
    --m_navCursor;
    const keel::String root = m_navStack[m_navCursor].rootUri.clone();
    const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
    ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
    return true;
}

bool DataInspector::NavigateForward() {
    if (m_navStack.empty() || (m_navCursor + 1u) >= m_navStack.size()) {
        return false;
    }
    if (IsDirty()) {
        m_pendingIntent = PendingIntent::Forward;
        return false;
    }
    ++m_navCursor;
    const keel::String root = m_navStack[m_navCursor].rootUri.clone();
    const keel::Array<InspectStep> p = CloneInspectPath(m_navStack[m_navCursor].path.as_ref());
    ApplyTargetInternal(root.as_ref(), p.as_ref(), false);
    return true;
}

void DataInspector::NavigateRelativeMarkdownLink(keel::StringRef relLink) {
    const keel::StringRef clean = StripLinkFragment(relLink.trim());
    if (clean.empty()) {
        return;
    }

    if (!m_path.empty()) {
        keel::Array<InspectStep> nextPath = CloneInspectPath(m_path.as_ref().slice(0u, m_path.size() - 1u));
        keel::usize start = 0u;
        while (start <= clean.size()) {
            keel::usize slash = start;
            while (slash < clean.size() && clean[slash] != '/' && clean[slash] != '\\') {
                ++slash;
            }
            const keel::StringRef seg = clean.substr(start, slash - start);
            if (seg == "..") {
                if (!nextPath.empty()) nextPath.pop_back();
            } else if (!seg.empty() && seg != ".") {
                InspectStep st{};
                st.kind = InspectStepKind::Child;
                st.name = keel::String::from(seg);
                nextPath.push_back(keel::move(st));
            }
            if (slash >= clean.size()) break;
            start = slash + 1u;
        }
        const keel::String root = m_rootUri.clone();
        RequestTarget(root.as_ref(), nextPath.as_ref());
        return;
    }

    const keel::StringRef dir = keel::path_dirname(m_rootUri.as_ref());
    const keel::String joined = dir.empty()
        ? keel::String::from(clean)
        : keel::path_join(dir, clean);
    const keel::String norm = keel::path_normalize(joined.as_ref());
    RequestTarget(norm.as_ref(), {});
}

InspectNodeKind DataInspector::EffectiveViewKind() const noexcept {
    switch (m_viewMode) {
        case InspectViewMode::Container:
            if (m_snapshot.CanViewAs(InspectViewMask::Container)) return InspectNodeKind::Container;
            break;
        case InspectViewMode::Tensor:
            if (m_snapshot.CanViewAs(InspectViewMask::Tensor)) {
                return m_snapshot.kind == InspectNodeKind::Table
                    ? InspectNodeKind::Table
                    : InspectNodeKind::Tensor;
            }
            break;
        case InspectViewMode::Signal:
            if (m_snapshot.CanViewAs(InspectViewMask::Signal)) return InspectNodeKind::Signal;
            break;
        case InspectViewMode::Image:
            if (m_snapshot.CanViewAs(InspectViewMask::Image)) return InspectNodeKind::Image;
            break;
        case InspectViewMode::Dicom:
            if (m_snapshot.CanViewAs(InspectViewMask::Dicom)) return InspectNodeKind::Dicom;
            break;
        case InspectViewMode::Figure:
            if (m_snapshot.CanViewAs(InspectViewMask::Figure)) return InspectNodeKind::Figure;
            break;
        case InspectViewMode::Text:
            if (m_snapshot.CanViewAs(InspectViewMask::Text)) return InspectNodeKind::Text;
            break;
        case InspectViewMode::Markdown:
            if (m_snapshot.CanViewAs(InspectViewMask::Markdown)) return InspectNodeKind::Markdown;
            break;
        case InspectViewMode::Hex:
            if (m_snapshot.CanViewAs(InspectViewMask::Hex)) return InspectNodeKind::Binary;
            break;
        case InspectViewMode::Auto:
            break;
    }
    return m_snapshot.kind;
}

void DataInspector::Render(
    Context& ui,
    IInspectSource& source,
    const DataInspectorOptions& opts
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
            .description = "Open any MAT, FIG, HDF5, Archive, JSON/XML, Audio, Image, DICOM, Table, Markdown, Text, or Binary file",
            .icon = Icon::Search()
        });
        return;
    }

    if (!ui.WantsTextInput()) {
        if (ui.ConsumeAction(KeyAction::NavigateBack)) {
            NavigateBack();
        } else if (ui.ConsumeAction(KeyAction::NavigateForward)) {
            NavigateForward();
        }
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
        bool extractIsDir = false;
        keel::String extractSuggested{};
        if (m_hasSnapshot && m_snapshot.ok &&
            source.CanExtractToDisk(m_rootUri.as_ref(), m_path.as_ref(), extractIsDir, extractSuggested)) {
            if (Button(ui, "Extract...", {
                    .icon = Icon::Download(),
                    .tooltip = extractIsDir
                        ? "Extract archive / folder contents to disk"
                        : "Extract current archive entry to disk",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Soft
                }).clicked) {
                keel::String rootCopy = m_rootUri.clone();
                keel::Array<InspectStep> pathCopy = CloneInspectPath(m_path.as_ref());
                const keel::StringRef baseDir = keel::path_dirname(m_rootUri.as_ref());

                FileDialogOptions dlg{};
                dlg.kind = extractIsDir ? FileDialogKind::SelectFolder : FileDialogKind::SaveFile;
                dlg.title = extractIsDir ? "Select Destination Folder for Extraction" : "Extract Archive Entry As";
                dlg.defaultPath = baseDir;
                if (!extractIsDir) {
                    dlg.defaultName = extractSuggested.as_ref();
                }
                Context* uiPtr = &ui;
                IInspectSource* srcPtr = &source;
                ShowFileDialogAsync(ui, dlg, [uiPtr, srcPtr, rootCopy = keel::move(rootCopy), pathCopy = keel::move(pathCopy)](
                    FileDialogResult res
                ) {
                    if (!res.accepted || res.paths.empty()) {
                        return;
                    }
                    keel::String err{};
                    if (srcPtr->ExtractToDisk(rootCopy.as_ref(), pathCopy.as_ref(), res.paths[0].as_ref(), err)) {
                        keel::discard(ShowToast(*uiPtr, {
                            .title = "Extracted to Disk",
                            .message = uiPtr->AllocString(res.paths[0].as_ref()),
                            .variant = UiVariant::Success,
                            .duration = 3.0f
                        }));
                    } else {
                        keel::discard(ShowToast(*uiPtr, {
                            .title = "Extraction Failed",
                            .message = uiPtr->AllocString(err.empty() ? keel::StringRef("Unable to extract target") : err.as_ref()),
                            .variant = UiVariant::Danger,
                            .duration = 4.0f
                        }));
                    }
                });
            }
        }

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
                if (m_signal) {
                    const auto& sel = m_signal->Selection();
                    if (sel.active && sel.DurationSec() > 0.0) {
                        actx.hasSignalSelection = true;
                        actx.selectionStartSec = sel.MinTimeSec();
                        actx.selectionEndSec = sel.MaxTimeSec();
                    }
                }
                if (actx.nodeKind == InspectNodeKind::Dicom && m_dicom) {
                    actx.activePageOrSlice = m_dicom->ActiveSlice();
                } else if (m_image) {
                    actx.activePageOrSlice = m_image->ActivePage();
                }
                if (m_hex) {
                    actx.activeByteOffset = m_hex->SelectedOffset();
                }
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
                    .tooltip = ui.FormatTooltip("Close Inspector", KeyAction::Cancel),
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                if (RequestClose() && opts.onClose) {
                    opts.onClose();
                }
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
        guikit::Text(ui, !m_snapshot.title.empty() ? m_snapshot.title.as_ref() : rootBase, {
            .role = TextRole::TitleSmall
        });
        if (IsDirty()) {
            Tag(ui, "Unsaved", {.size = UiSize::Sm, .variant = UiVariant::Warning});
        }
        if (!m_snapshot.subtitle.empty()) {
            guikit::Text(ui, m_snapshot.subtitle.as_ref(), {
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
                .tooltip = ui.FormatTooltip("Back", KeyAction::NavigateBack),
                .disabled = !canBack,
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            NavigateBack();
        }
        if (Button(ui, "", {
                .icon = Icon::ArrowRight(),
                .tooltip = ui.FormatTooltip("Forward", KeyAction::NavigateForward),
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

        if (m_hasSnapshot && m_snapshot.ok) {
            struct ViewChoice {
                InspectViewMode mode;
                keel::StringRef label;
                bool matchesCurrent;
            };
            keel::StaticArray<ViewChoice, 9> choices{};
            keel::StaticArray<keel::StringRef, 9> choiceLabels{};
            keel::usize choiceCount = 0u;
            const InspectNodeKind eff = EffectiveViewKind();

            auto pushChoice = [&](InspectViewMode vm, keel::StringRef lbl, bool matches) {
                if (choiceCount < 9u) {
                    choices[choiceCount] = ViewChoice{vm, lbl, matches};
                    choiceLabels[choiceCount] = lbl;
                    ++choiceCount;
                }
            };

            if (m_snapshot.CanViewAs(InspectViewMask::Figure)) {
                pushChoice(InspectViewMode::Figure, "Figure", eff == InspectNodeKind::Figure);
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Dicom)) {
                pushChoice(InspectViewMode::Dicom, "DICOM", eff == InspectNodeKind::Dicom);
            } else if (m_snapshot.CanViewAs(InspectViewMask::Image)) {
                pushChoice(InspectViewMode::Image, "Image", eff == InspectNodeKind::Image);
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Signal)) {
                pushChoice(InspectViewMode::Signal, "Signal", eff == InspectNodeKind::Signal);
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Markdown)) {
                pushChoice(InspectViewMode::Markdown, "Markdown", eff == InspectNodeKind::Markdown);
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Tensor)) {
                pushChoice(
                    InspectViewMode::Tensor,
                    m_snapshot.tensor.isTable || m_snapshot.kind == InspectNodeKind::Table ? "Table" : "Grid",
                    eff == InspectNodeKind::Tensor || eff == InspectNodeKind::Table
                );
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Container)) {
                pushChoice(
                    InspectViewMode::Container,
                    m_snapshot.children.empty() ? "Metadata" : "Items",
                    eff == InspectNodeKind::Container
                );
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Text)) {
                pushChoice(InspectViewMode::Text, "Text", eff == InspectNodeKind::Text);
            }
            if (m_snapshot.CanViewAs(InspectViewMask::Hex)) {
                pushChoice(InspectViewMode::Hex, "Hex", eff == InspectNodeKind::Binary);
            }
            if (choiceCount == 0u) {
                pushChoice(InspectViewMode::Auto, "Overview", true);
            }

            keel::i32 activeIdx = 0;
            for (keel::usize ci = 0u; ci < choiceCount; ++ci) {
                if (choices[ci].matchesCurrent) {
                    activeIdx = keel::as<keel::i32>(ci);
                    break;
                }
            }

            if (Select(
                    ui,
                    activeIdx,
                    keel::ArrayRef<keel::StringRef>(choiceLabels.data(), choiceCount),
                    SelectOptions{
                        .tooltip = "Active data representation",
                        .size = UiSize::Sm,
                        .width = AxisSize::Fixed(128.0f)
                    }
                ).changed) {
                if (activeIdx >= 0 && keel::as<keel::usize>(activeIdx) < choiceCount) {
                    const InspectViewMode nextVm = choices[keel::as<keel::usize>(activeIdx)].mode;
                    m_viewMode = nextVm;
                    if (nextVm != InspectViewMode::Signal) {
                        StopSignalPlaybackIfAllocated();
                    }
                }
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
        RequestTarget(root.as_ref(), trimmed.as_ref());
    }

    // Unsaved-edits Save / Discard / Cancel guard banner
    if (m_pendingIntent != PendingIntent::None) {
        if (!IsDirty()) {
            ExecutePendingIntent(opts);
        } else {
            const UiTheme& theme = ui.GetTheme();
            const Color warnBg = theme.GetSemanticAccent(UiVariant::Warning).WithAlphaF(theme.SoftTintAlpha());
            auto promptBar = Box(ui, {
                .direction = FlexDirection::Row,
                .gap = 8.0f,
                .padding = Padding::Symmetric(12.0f, 6.0f),
                .align = Alignment::Center,
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit,
                .background = StateColor::FromColor(warnBg)
            });
            keel::discard(promptBar);

            Tag(ui, "Unsaved Changes", {.size = UiSize::Sm, .variant = UiVariant::Warning});
            guikit::Text(ui, "Save changes to the current document before leaving?", {
                .role = TextRole::LabelMedium
            });
            Spacer(ui);
            if (Button(ui, "Save & Continue", {
                    .icon = Icon::Save(),
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Solid,
                    .variant = UiVariant::Primary
                }).clicked) {
                if (SaveDirtyChanges(source)) {
                    ExecutePendingIntent(opts);
                }
            }
            if (Button(ui, "Discard", {
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Soft,
                    .variant = UiVariant::Danger
                }).clicked) {
                DiscardDirtyChanges();
                ExecutePendingIntent(opts);
            }
            if (Button(ui, "Cancel", {
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                m_pendingIntent = PendingIntent::None;
            }
        }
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
            Container().Render(
                ui,
                m_snapshot,
                [&](const InspectStep& step) { drillStep = step.Clone(); },
                true
            );
            if (drillStep.has_value()) {
                keel::Array<InspectStep> nextPath = CloneInspectPath(m_path.as_ref());
                nextPath.push_back(drillStep.value().Clone());
                const keel::String root = m_rootUri.clone();
                RequestTarget(root.as_ref(), nextPath.as_ref());
            }
            break;
        }
        case InspectNodeKind::Tensor:
        case InspectNodeKind::Table:
            Tensor().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.tensor,
                true
            );
            break;
        case InspectNodeKind::Signal:
            Signal().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.signal,
                true
            );
            break;
        case InspectNodeKind::Image:
            Image().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.image,
                true
            );
            break;
        case InspectNodeKind::Dicom:
            Dicom().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.image,
                m_snapshot.attributes.as_ref(),
                true
            );
            break;
        case InspectNodeKind::Figure:
            Figure().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.figure,
                true
            );
            break;
        case InspectNodeKind::Text:
            Text().RenderWithSession(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.text,
                m_textSession,
                opts.editMode,
                true
            );
            break;
        case InspectNodeKind::Markdown:
            Markdown().RenderWithSession(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.text,
                m_textSession,
                opts.editMode,
                true,
                [this](keel::StringRef relLink) { NavigateRelativeMarkdownLink(relLink); }
            );
            break;
        case InspectNodeKind::Binary:
            Hex().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.binary,
                true
            );
            break;
    }
}

} // namespace guikit::inspector
