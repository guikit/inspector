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
#include "guikit/plot/figure_exporter.hpp"
#include "keel/arena.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/io.h"
#include "keel/math.h"

namespace guikit::inspector {

namespace {

struct ScopedSyncSource {
    IInspectSource& src;
    bool wasAsync = false;

    explicit ScopedSyncSource(IInspectSource& s) : src(s), wasAsync(s.IsAsyncEnabled()) {
        if (wasAsync) {
            src.SetAsyncEnabled(false);
        }
    }

    ~ScopedSyncSource() noexcept {
        if (wasAsync) {
            src.SetAsyncEnabled(true);
        }
    }

    ScopedSyncSource(const ScopedSyncSource&) = delete;
    ScopedSyncSource& operator=(const ScopedSyncSource&) = delete;
};

void AppendDelimitedCell(keel::String& out, keel::StringRef cell, char delimiter) {
    bool needsQuotes = false;
    for (keel::usize i = 0u; i < cell.size(); ++i) {
        const char ch = cell[i];
        if (ch == delimiter || ch == '"' || ch == '\n' || ch == '\r') {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) {
        out.append(cell);
        return;
    }
    out.push_back('"');
    for (keel::usize i = 0u; i < cell.size(); ++i) {
        if (cell[i] == '"') {
            out.push_back('"');
        }
        out.push_back(cell[i]);
    }
    out.push_back('"');
}

void AppendJsonEscaped(keel::String& out, keel::StringRef text) {
    out.push_back('"');
    for (keel::usize i = 0u; i < text.size(); ++i) {
        const keel::u8 ch = keel::as<keel::u8>(text[i]);
        switch (ch) {
            case '"':  out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (ch < 0x20u) {
                    constexpr char kHex[17] = "0123456789abcdef";
                    out.append("\\u00");
                    out.push_back(kHex[(ch >> 4u) & 0x0Fu]);
                    out.push_back(kHex[ch & 0x0Fu]);
                } else {
                    out.push_back(keel::as<char>(ch));
                }
                break;
        }
    }
    out.push_back('"');
}

void WriteLe16(keel::u8* dst, keel::u16 v) noexcept {
    dst[0] = keel::as<keel::u8>(v & 0xFFu);
    dst[1] = keel::as<keel::u8>((v >> 8u) & 0xFFu);
}

void WriteLe32(keel::u8* dst, keel::u32 v) noexcept {
    dst[0] = keel::as<keel::u8>(v & 0xFFu);
    dst[1] = keel::as<keel::u8>((v >> 8u) & 0xFFu);
    dst[2] = keel::as<keel::u8>((v >> 16u) & 0xFFu);
    dst[3] = keel::as<keel::u8>((v >> 24u) & 0xFFu);
}

keel::String SanitizeExportStem(keel::StringRef raw) {
    keel::StringRef s = keel::path_stem(raw);
    if (s.empty()) {
        s = raw;
    }
    keel::String out{};
    out.reserve(s.size());
    for (keel::usize i = 0u; i < s.size(); ++i) {
        const char ch = s[i];
        const bool unsafe = (ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
                             ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|');
        out.push_back(unsafe ? '_' : ch);
    }
    if (out.empty()) {
        out = keel::String::from("export");
    }
    return out;
}

keel::String BuildDisplayPathText(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
    keel::String out = keel::String::from(keel::path_basename(rootUri));
    if (out.empty()) {
        out = keel::String::from(rootUri);
    }
    for (keel::usize i = 0u; i < path.size(); ++i) {
        if (path[i].kind == InspectStepKind::Child) {
            out.push_back('/');
            out.append(path[i].name.as_ref());
        } else if (path[i].kind == InspectStepKind::Cell && !path[i].name.empty()) {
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

bool DataInspector::CanShowNodesView() const noexcept {
    if (!m_snapshot.CanViewAs(InspectViewMask::Container)) {
        return false;
    }
    return !m_snapshot.children.empty() ||
           (m_snapshot.kind == InspectNodeKind::Container && m_snapshot.attributes.empty());
}

bool DataInspector::CanShowMetaView() const noexcept {
    return !m_snapshot.attributes.empty();
}

bool DataInspector::IsMetaViewActive() const noexcept {
    const bool hasMeta = CanShowMetaView();
    if (!hasMeta) {
        return false;
    }
    if (m_viewMode == InspectViewMode::Meta) {
        return true;
    }
    if (m_viewMode == InspectViewMode::Nodes) {
        return false;
    }
    return EffectiveViewKind() == InspectNodeKind::Container && !CanShowNodesView();
}

InspectNodeKind DataInspector::EffectiveViewKind() const noexcept {
    switch (m_viewMode) {
        case InspectViewMode::Nodes:
            if (CanShowNodesView() || m_snapshot.CanViewAs(InspectViewMask::Container)) {
                return InspectNodeKind::Container;
            }
            break;
        case InspectViewMode::Meta:
            if (CanShowMetaView()) {
                return InspectNodeKind::Container;
            }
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

keel::String DataInspector::SuggestedExportStem() const {
    if (!m_path.empty()) {
        for (keel::usize i = m_path.size(); i > 0u; --i) {
            const auto& st = m_path[i - 1u];
            if (st.kind == InspectStepKind::Child && !st.name.empty()) {
                return SanitizeExportStem(st.name.as_ref());
            }
        }
    }
    if (!m_rootUri.empty()) {
        return SanitizeExportStem(keel::path_basename(m_rootUri.as_ref()));
    }
    return keel::String::from("export");
}

void DataInspector::SyncSnapshot(Context& ui, IInspectSource& source) {
    if (source.Pump()) {
        ui.InvalidateAll();
    }
    if (!HasTarget()) {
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
}

void DataInspector::TriggerExtractDialog(
    Context& ui,
    IInspectSource& source,
    keel::StringRef defaultDirectory
) {
    if (!HasTarget()) {
        return;
    }
    bool extractIsDir = false;
    keel::String extractSuggested{};
    if (!source.CanExtractToDisk(m_rootUri.as_ref(), m_path.as_ref(), extractIsDir, extractSuggested)) {
        return;
    }
    keel::String rootCopy = m_rootUri.clone();
    keel::Array<InspectStep> pathCopy = CloneInspectPath(m_path.as_ref());
    const keel::StringRef baseDir = !defaultDirectory.empty()
        ? defaultDirectory
        : keel::path_dirname(m_rootUri.as_ref());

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

void DataInspector::RenderNavigationControls(
    Context& ui,
    IInspectSource& source,
    const DataInspectorOptions& opts
) {
    SyncSnapshot(ui, source);
    if (!HasTarget()) {
        return;
    }

    const bool canBack = CanNavigateBack();
    const bool canFwd = CanNavigateForward();

    if (Button(ui, "", {
            .icon = Icon::ArrowLeft(),
            .square = true,
            .tooltip = ui.FormatTooltip("Back", KeyAction::NavigateBack),
            .disabled = !canBack,
            .size = UiSize::Sm,
            .style = ButtonStyle::Ghost
        }).clicked) {
        NavigateBack();
    }
    if (Button(ui, "", {
            .icon = Icon::ArrowRight(),
            .square = true,
            .tooltip = ui.FormatTooltip("Forward", KeyAction::NavigateForward),
            .disabled = !canFwd,
            .size = UiSize::Sm,
            .style = ButtonStyle::Ghost
        }).clicked) {
        NavigateForward();
    }
    if (Button(ui, "", {
            .icon = Icon::ArrowUp(),
            .square = true,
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
        .icon = Icon::Folder(),
        .tooltip = m_rootUri.as_ref()
    });
    for (keel::usize i = 0u; i < m_path.size(); ++i) {
        if (m_path[i].kind == InspectStepKind::Child) {
            segments.push_back(AddressBarSegment{.text = m_path[i].name.as_ref()});
        } else if (m_path[i].kind == InspectStepKind::Cell && !m_path[i].name.empty()) {
            segments.push_back(AddressBarSegment{.text = m_path[i].name.as_ref()});
        } else {
            const keel::StringRef idxLbl = ui.Format("[{}]", m_path[i].index + 1u);
            segments.push_back(AddressBarSegment{.text = idxLbl});
        }
    }

    keel::Optional<keel::usize> pendingTrimDepth{};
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

    if (IsDirty()) {
        Tag(ui, "Unsaved", {.size = UiSize::Sm, .variant = UiVariant::Warning});
    }

    if (m_hasSnapshot && m_snapshot.ok) {
        struct ViewChoice {
            InspectViewMode mode;
            keel::StringRef label;
            bool matchesCurrent;
        };
        keel::StaticArray<ViewChoice, 10> choices{};
        keel::StaticArray<keel::StringRef, 10> choiceLabels{};
        keel::usize choiceCount = 0u;
        const InspectNodeKind eff = EffectiveViewKind();
        const bool metaActive = IsMetaViewActive();

        auto pushChoice = [&](InspectViewMode vm, keel::StringRef lbl, bool matches) {
            if (choiceCount < 10u) {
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
        if (CanShowNodesView()) {
            pushChoice(
                InspectViewMode::Nodes,
                "Nodes",
                eff == InspectNodeKind::Container && !metaActive
            );
        }
        if (CanShowMetaView()) {
            pushChoice(
                InspectViewMode::Meta,
                "Meta",
                eff == InspectNodeKind::Container && metaActive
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

    if (opts.showExtractButton) {
        bool extractIsDir = false;
        keel::String extractSuggested{};
        if (m_hasSnapshot && m_snapshot.ok &&
            source.CanExtractToDisk(m_rootUri.as_ref(), m_path.as_ref(), extractIsDir, extractSuggested)) {
            if (Button(ui, "", {
                    .icon = Icon::Download(),
                    .square = true,
                    .tooltip = extractIsDir
                        ? "Extract archive / folder contents to disk..."
                        : "Extract current archive entry to disk...",
                    .size = UiSize::Sm,
                    .style = ButtonStyle::Ghost
                }).clicked) {
                TriggerExtractDialog(ui, source);
            }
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
                .square = true,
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
                .square = true,
                .tooltip = ui.FormatTooltip("Close Inspector", KeyAction::Cancel),
                .size = UiSize::Sm,
                .style = ButtonStyle::Ghost
            }).clicked) {
            if (RequestClose() && opts.onClose) {
                opts.onClose();
            }
        }
    }

    if (pendingTrimDepth.has_value()) {
        const keel::usize d = pendingTrimDepth.value();
        keel::Array<InspectStep> trimmed = CloneInspectPath(m_path.as_ref().slice(0u, d));
        const keel::String root = m_rootUri.clone();
        RequestTarget(root.as_ref(), trimmed.as_ref());
    }
}

void DataInspector::RenderViewMenuItems(MenuScope& menu, Context& ui) {
    keel::discard(ui);
    if (!HasTarget() || !m_hasSnapshot || !m_snapshot.ok) {
        keel::discard(menu.Item("No active view options", {.disabled = true}));
        return;
    }

    switch (EffectiveViewKind()) {
        case InspectNodeKind::Container: {
            if (menu.Item("Filter...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                Container().OpenFind();
            }
            break;
        }
        case InspectNodeKind::Text: {
            auto& ed = Text();
            if (menu.Item("Find...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                ed.Controller().OpenFind();
            }
            if (menu.Item("Go to Line...", {.action = KeyAction::GoToLine})) {
                ed.Controller().OpenGoToLine();
            }
            menu.Separator();
            bool wrap = ed.WordWrap();
            if (menu.Checkbox("Word Wrap", wrap).changed) ed.SetWordWrap(wrap);
            bool minimap = ed.ShowMinimap();
            if (menu.Checkbox("Minimap", minimap).changed) ed.SetShowMinimap(minimap);
            bool ws = ed.ShowWhitespace();
            if (menu.Checkbox("Visible Whitespace", ws).changed) ed.SetShowWhitespace(ws);
            bool fold = ed.CodeFolding();
            if (menu.Checkbox("Code Folding", fold).changed) ed.SetCodeFolding(fold);
            break;
        }
        case InspectNodeKind::Markdown: {
            auto& md = Markdown();
            if (menu.Item("Find...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                md.OpenFind();
            }
            menu.Separator();
            MarkdownSubMode sub = md.SubMode();
            if (menu.Radio("Preview", sub, MarkdownSubMode::Preview).changed) md.SetSubMode(sub);
            if (menu.Radio("Split Editor & Preview", sub, MarkdownSubMode::Split).changed) md.SetSubMode(sub);
            if (menu.Radio("Source Editor", sub, MarkdownSubMode::Source).changed) md.SetSubMode(sub);

            menu.Separator();
            auto& ed = md.SourceEditor();
            const bool sourceVisible = (sub != MarkdownSubMode::Preview);
            bool wrap = ed.WordWrap();
            if (menu.Checkbox("Word Wrap", wrap, {.disabled = !sourceVisible}).changed) ed.SetWordWrap(wrap);
            bool minimap = ed.ShowMinimap();
            if (menu.Checkbox("Minimap", minimap, {.disabled = !sourceVisible}).changed) ed.SetShowMinimap(minimap);
            bool ws = ed.ShowWhitespace();
            if (menu.Checkbox("Visible Whitespace", ws, {.disabled = !sourceVisible}).changed) ed.SetShowWhitespace(ws);
            bool fold = ed.CodeFolding();
            if (menu.Checkbox("Code Folding", fold, {.disabled = !sourceVisible}).changed) ed.SetCodeFolding(fold);
            break;
        }
        case InspectNodeKind::Image: {
            auto& img = Image();
            bool sb = img.ShowSidebar();
            if (menu.Checkbox("Tone & Histogram Sidebar", sb).changed) img.SetShowSidebar(sb);
            break;
        }
        case InspectNodeKind::Dicom: {
            auto& dcm = Dicom();
            if (menu.Item("Filter DICOM Tags...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                dcm.OpenFind();
            }
            menu.Separator();
            bool sb = dcm.ShowToneSidebar();
            if (menu.Checkbox("Tone & Histogram Sidebar", sb).changed) dcm.SetShowToneSidebar(sb);
            bool tags = dcm.ShowTagsPanel();
            if (menu.Checkbox("DICOM Tags Panel", tags).changed) dcm.SetShowTagsPanel(tags);
            break;
        }
        case InspectNodeKind::Tensor:
        case InspectNodeKind::Table: {
            auto& ten = Tensor();
            if (menu.Item("Find Cell...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                ten.OpenFind();
            }
            menu.Separator();
            bool heat = ten.Heatmap();
            if (menu.Checkbox("Heatmap Coloring", heat).changed) ten.SetHeatmap(heat);
            bool stats = ten.ShowStats();
            if (menu.Checkbox("Summary Statistics Bar", stats).changed) ten.SetShowStats(stats);
            menu.Separator();
            if (auto fmtMenu = menu.SubMenu("Number Format")) {
                InspectNumberFormat fmt = ten.NumberFormat();
                if (fmtMenu.Radio("Compact", fmt, InspectNumberFormat::Compact).changed) ten.SetNumberFormat(fmt);
                if (fmtMenu.Radio("Fixed", fmt, InspectNumberFormat::Fixed).changed) ten.SetNumberFormat(fmt);
                if (fmtMenu.Radio("Scientific", fmt, InspectNumberFormat::Scientific).changed) ten.SetNumberFormat(fmt);
            }
            break;
        }
        case InspectNodeKind::Signal: {
            auto& sig = Signal();
            SignalSubMode sm = sig.SubMode();
            if (menu.Radio("Waveform + Spectrogram", sm, SignalSubMode::Split).changed) sig.SetSubMode(sm);
            if (menu.Radio("Waveform Only", sm, SignalSubMode::Waveform).changed) sig.SetSubMode(sm);
            if (menu.Radio("Spectrogram Only", sm, SignalSubMode::Spectrogram).changed) sig.SetSubMode(sm);
            if (menu.Radio("Samples Grid", sm, SignalSubMode::SamplesGrid).changed) sig.SetSubMode(sm);
            menu.Separator();
            if (auto freqMenu = menu.SubMenu("Frequency Scale")) {
                FrequencyScale fs = sig.FreqScale();
                if (freqMenu.Radio("Linear (Hz)", fs, FrequencyScale::Linear).changed) sig.SetFreqScale(fs);
                if (freqMenu.Radio("Logarithmic", fs, FrequencyScale::Logarithmic).changed) sig.SetFreqScale(fs);
            }
            if (auto ampMenu = menu.SubMenu("Amplitude Scale")) {
                AmplitudeScale as = sig.AmpScale();
                if (ampMenu.Radio("dBFS", as, AmplitudeScale::dBFS).changed) sig.SetAmpScale(as);
                if (ampMenu.Radio("Linear", as, AmplitudeScale::Linear).changed) sig.SetAmpScale(as);
            }
            break;
        }
        case InspectNodeKind::Figure: {
            if (m_snapshot.figure.figureCount > 1u) {
                auto& fig = Figure();
                bool ov = fig.Explorer().IsOverview();
                if (menu.Checkbox("All Figures Overview", ov).changed) {
                    if (ov) {
                        fig.Explorer().OpenOverview();
                    } else if (fig.FigureHost().FigureCount() > 0u) {
                        fig.Explorer().OpenFigure(fig.FigureHost().FigureSummaryAt(0u).nodeId);
                    }
                }
            } else {
                keel::discard(menu.Item("No additional figure panels", {.disabled = true}));
            }
            break;
        }
        case InspectNodeKind::Binary: {
            auto& hx = Hex();
            if (menu.Item("Find...", {.action = KeyAction::Find, .icon = Icon::Search()})) {
                hx.OpenFind();
            }
            if (menu.Item("Go to Offset...", {.action = KeyAction::GoToLine})) {
                hx.OpenGoToOffset();
            }
            menu.Separator();
            bool interp = hx.ShowInterpreter();
            if (menu.Checkbox("Data Interpreter Panel", interp).changed) hx.SetShowInterpreter(interp);
            bool be = hx.BigEndian();
            if (menu.Checkbox("Big-Endian Byte Order", be).changed) hx.SetBigEndian(be);
            break;
        }
    }
}

void DataInspector::RenderExportMenuItems(
    MenuScope& menu,
    Context& ui,
    IInspectSource& source,
    keel::StringRef defaultDirectory
) {
    const bool hasOk = HasTarget() && m_hasSnapshot && m_snapshot.ok;
    bool extractIsDir = false;
    keel::String extractSuggested{};
    const bool canExtract = hasOk &&
        source.CanExtractToDisk(m_rootUri.as_ref(), m_path.as_ref(), extractIsDir, extractSuggested);
    const bool canTensor = hasOk && m_snapshot.CanViewAs(InspectViewMask::Tensor);
    const bool canImage = hasOk &&
        (m_snapshot.CanViewAs(InspectViewMask::Image) || m_snapshot.CanViewAs(InspectViewMask::Dicom));
    const bool canFigure = hasOk && m_snapshot.CanViewAs(InspectViewMask::Figure);
    const bool canSignal = hasOk && m_snapshot.CanViewAs(InspectViewMask::Signal);
    const bool canMetaJson = hasOk && !m_snapshot.attributes.empty();
    const bool canRawBytes = hasOk &&
        (m_snapshot.CanViewAs(InspectViewMask::Hex) || m_snapshot.binary.totalBytes > 0u);

    const keel::StringRef baseDir = !defaultDirectory.empty()
        ? defaultDirectory
        : keel::path_dirname(m_rootUri.as_ref());
    const keel::String stem = SuggestedExportStem();

    auto launchSaveExport = [&](
        keel::StringRef dlgTitle,
        keel::StringRef filterName,
        keel::StringRef filterPattern,
        keel::StringRef extSuffix,
        keel::StringRef toastSuccessTitle,
        auto exportFn
    ) {
        const keel::String defName = keel::format("{}{}", stem.as_ref(), extSuffix);
        FileDialogFilter flt[1] = {
            {.name = filterName, .pattern = filterPattern}
        };
        FileDialogOptions dlg{};
        dlg.kind = FileDialogKind::SaveFile;
        dlg.title = dlgTitle;
        dlg.defaultPath = baseDir;
        dlg.defaultName = defName.as_ref();
        dlg.filters = keel::ArrayRef<FileDialogFilter>(flt, 1u);

        Context* uiPtr = &ui;
        ShowFileDialogAsync(ui, dlg, [uiPtr, toastTitle = keel::String::from(toastSuccessTitle), exportFn = keel::move(exportFn)](
            FileDialogResult res
        ) mutable {
            if (!res.accepted || res.paths.empty()) {
                return;
            }
            keel::String err{};
            if (exportFn(res.paths[0].as_ref(), &err)) {
                keel::discard(ShowToast(*uiPtr, {
                    .title = uiPtr->AllocString(toastTitle.as_ref()),
                    .message = uiPtr->AllocString(res.paths[0].as_ref()),
                    .variant = UiVariant::Success,
                    .duration = 3.0f
                }));
            } else {
                keel::discard(ShowToast(*uiPtr, {
                    .title = "Export Failed",
                    .message = uiPtr->AllocString(err.empty() ? keel::StringRef("Unable to write exported file") : err.as_ref()),
                    .variant = UiVariant::Danger,
                    .duration = 4.0f
                }));
            }
        });
    };

    if (menu.Item(
            extractIsDir ? "Extract Archive / Folder..." : "Extract From Archive...",
            {.icon = Icon::Download(), .disabled = !canExtract}
        ).clicked) {
        TriggerExtractDialog(ui, source, baseDir);
    }

    menu.Separator();

    if (menu.Item("Export 2D Slice as CSV...", {.disabled = !canTensor}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Active 2D Slice as CSV",
            "CSV File (*.csv)",
            "*.csv",
            ".csv",
            "Exported CSV Slice",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportDelimitedSlice(*srcPtr, dst, ',', 4096u, 512u, err);
            }
        );
    }
    if (menu.Item("Export 2D Slice as TSV...", {.disabled = !canTensor}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Active 2D Slice as TSV",
            "TSV File (*.tsv)",
            "*.tsv",
            ".tsv",
            "Exported TSV Slice",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportDelimitedSlice(*srcPtr, dst, '\t', 4096u, 512u, err);
            }
        );
    }
    if (menu.Item("Export Image / Slice as PNG...", {.disabled = !canImage}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Image / Slice as PNG",
            "PNG Image (*.png)",
            "*.png",
            ".png",
            "Exported PNG Image",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportImagePng(*srcPtr, dst, err);
            }
        );
    }
    if (menu.Item("Export Figure as PNG...", {.disabled = !canFigure}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Figure as PNG",
            "PNG Image (*.png)",
            "*.png",
            ".png",
            "Exported Figure PNG",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportFigurePng(*srcPtr, dst, 1400u, 980u, err);
            }
        );
    }
    if (menu.Item("Export Figure as SVG...", {.disabled = !canFigure}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Figure as SVG",
            "SVG Vector Graphic (*.svg)",
            "*.svg",
            ".svg",
            "Exported Figure SVG",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportFigureSvg(*srcPtr, dst, 1200u, 800u, err);
            }
        );
    }
    if (menu.Item("Export Audio / Selection as WAV...", {.disabled = !canSignal}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Audio / Selection as WAV",
            "WAV Audio (*.wav)",
            "*.wav",
            ".wav",
            "Exported WAV Audio",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportSignalWav(*srcPtr, dst, err);
            }
        );
    }

    menu.Separator();

    if (menu.Item("Export Metadata as JSON...", {.disabled = !canMetaJson}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Metadata / Tags as JSON",
            "JSON Document (*.json)",
            "*.json",
            "_metadata.json",
            "Exported Metadata JSON",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportMetadataJson(*srcPtr, dst, err);
            }
        );
    }
    if (menu.Item("Export Raw Bytes...", {.disabled = !canRawBytes}).clicked) {
        IInspectSource* srcPtr = &source;
        launchSaveExport(
            "Export Raw Bytes to File",
            "Binary File (*.*)",
            "*.*",
            ".bin",
            "Exported Raw Bytes",
            [this, srcPtr](keel::StringRef dst, keel::String* err) {
                return ExportRawBytes(*srcPtr, dst, err);
            }
        );
    }
}

bool DataInspector::ExportDelimitedSlice(
    IInspectSource& source,
    keel::StringRef destPath,
    char delimiter,
    keel::u32 maxRows,
    keel::u32 maxCols,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    InspectNodeSnapshot snap{};
    bool pending = false;
    if (!source.QueryNode(m_rootUri.as_ref(), m_path.as_ref(), snap, pending) ||
        !snap.ok || !snap.CanViewAs(InspectViewMask::Tensor)) {
        if (outError) *outError = keel::String::from("Active node does not expose a 2D slice or table");
        return false;
    }

    InspectSliceSpec slice = m_tensor ? m_tensor->SliceSpec().Clone() : InspectSliceSpec{};
    slice.NormalizeForDims(snap.tensor.dims.as_ref());
    const keel::u64 totalRows = snap.tensor.RowsForAxes(slice.rowDim);
    const keel::u64 totalCols = snap.tensor.ColsForAxes(slice.colDim);
    const keel::u32 rCnt = keel::as<keel::u32>(totalRows > maxRows ? maxRows : totalRows);
    const keel::u32 cCnt = keel::as<keel::u32>(totalCols > maxCols ? maxCols : totalCols);

    InspectTensorTile tile{};
    if (!source.QueryTensorTile(m_rootUri.as_ref(), m_path.as_ref(), slice, 0u, 0u, rCnt, cCnt, tile, pending)) {
        if (outError) *outError = keel::String::from("Failed to read tensor slice");
        return false;
    }

    keel::String out{};
    if (snap.tensor.isTable && !snap.tensor.tableColumns.empty()) {
        for (keel::u32 c = 0u; c < tile.colCount; ++c) {
            if (c > 0u) out.push_back(delimiter);
            if (c < snap.tensor.tableColumns.size()) {
                AppendDelimitedCell(out, snap.tensor.tableColumns[c].name.as_ref(), delimiter);
            } else {
                const keel::String fallbackCol = keel::format("Col{}", c + 1u);
                AppendDelimitedCell(out, fallbackCol.as_ref(), delimiter);
            }
        }
        out.push_back('\n');
    }

    for (keel::u32 r = 0u; r < tile.rowCount; ++r) {
        if (r > 0u) out.push_back('\n');
        for (keel::u32 c = 0u; c < tile.colCount; ++c) {
            if (c > 0u) out.push_back(delimiter);
            const keel::usize idx = keel::as<keel::usize>(r) * tile.colCount + c;
            if (tile.hasStrings) {
                if (idx < tile.stringValues.size()) {
                    AppendDelimitedCell(out, tile.stringValues[idx].as_ref(), delimiter);
                }
            } else if (idx < tile.realValues.size()) {
                const keel::String num = FormatInspectNumber(tile.realValues[idx], InspectNumberFormat::Compact, 8);
                AppendDelimitedCell(out, num.as_ref(), delimiter);
            }
        }
    }
    out.push_back('\n');

    if (!keel::fs_write_file(
            destPath,
            keel::ByteRef(reinterpret_cast<const keel::u8*>(out.data()), out.size())
        ).is_ok()) {
        if (outError) *outError = keel::String::from("Failed to write exported slice file to disk");
        return false;
    }
    return true;
}

bool DataInspector::ExportImagePng(
    IInspectSource& source,
    keel::StringRef destPngPath,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    InspectNodeSnapshot snap{};
    bool pending = false;
    if (!source.QueryNode(m_rootUri.as_ref(), m_path.as_ref(), snap, pending) || !snap.ok ||
        (!snap.CanViewAs(InspectViewMask::Image) && !snap.CanViewAs(InspectViewMask::Dicom))) {
        if (outError) *outError = keel::String::from("Active node does not expose an image or DICOM slice");
        return false;
    }

    const bool isDicom = snap.CanViewAs(InspectViewMask::Dicom) &&
        (EffectiveViewKind() == InspectNodeKind::Dicom || !snap.CanViewAs(InspectViewMask::Image));
    keel::u32 pageIdx = 0u;
    ImageViewParams params{};
    if (isDicom) {
        if (m_dicom) {
            pageIdx = m_dicom->ActiveSlice();
            params = m_dicom->ViewParams();
        } else {
            pageIdx = snap.image.pageCount > 1u ? (snap.image.pageCount / 2u) : 0u;
            if (snap.image.hasDefaultWindow && snap.image.defaultWindowWidth > 0.0f) {
                params.initialized = true;
                params.channels[0].window = snap.image.defaultWindowWidth;
                params.channels[0].level = snap.image.defaultWindowCenter;
                params.channels[0].gamma = 1.0f;
            }
        }
    } else if (m_image) {
        pageIdx = m_image->ActivePage();
        params = m_image->ViewParams();
    }
    if (snap.image.pageCount > 0u && pageIdx >= snap.image.pageCount) {
        pageIdx = snap.image.pageCount - 1u;
    }

    InspectImagePlane plane{};
    if (!source.QueryImagePlane(m_rootUri.as_ref(), m_path.as_ref(), pageIdx, plane, pending)) {
        if (outError) *outError = keel::String::from("Failed to decode image plane for PNG export");
        return false;
    }

    keel::Array<keel::u32> abgr{};
    keel::u32 outW = 0u;
    keel::u32 outH = 0u;
    if (!guikit::detail::ImageView::RenderDisplayAbgr(plane.AsImageViewData(), params, abgr, outW, outH)) {
        if (outError) *outError = keel::String::from("Failed to render tone-mapped image buffer");
        return false;
    }
    if (!guikit::plot::FigureExporter::SaveAbgrPixelsToPng(abgr.as_ref(), outW, outH, destPngPath)) {
        if (outError) *outError = keel::String::from("Failed to write PNG file to disk");
        return false;
    }
    return true;
}

bool DataInspector::ExportFigureImpl(
    IInspectSource& source,
    keel::StringRef destPath,
    bool asSvg,
    keel::u32 widthPx,
    keel::u32 heightPx,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    keel::Arena sceneArena(64u * 1024u);
    guikit::plot::FigureSceneView scene{};

    if (m_figure && m_figure->FigureHost().FigureCount() > 0u) {
        auto& host = m_figure->FigureHost();
        auto& exp = m_figure->Explorer();
        keel::i32 figId = exp.ActiveFigureId();
        if (figId < 0 || host.FindFigure(figId) == nullptr) {
            figId = host.ActiveFigureId();
        }
        if (figId < 0 || host.FindFigure(figId) == nullptr) {
            figId = host.FigureSummaryAt(0u).nodeId;
        }
        if (!host.TryGetFigureScene(figId, host.SceneGeneration(), sceneArena, scene)) {
            if (outError) *outError = keel::String::from("Failed to build active figure scene");
            return false;
        }
        const auto states = exp.Canvas().InteractiveStates();
        const keel::i32 focusedAxes = exp.IsSubplotFocused() ? exp.FocusedAxesId() : -1;
        const bool ok = asSvg
            ? guikit::plot::FigureExporter::SaveSvgToFile(scene, destPath, widthPx, heightPx, states, focusedAxes)
            : guikit::plot::FigureExporter::SavePngToFile(scene, destPath, widthPx, heightPx, states, focusedAxes);
        if (!ok && outError) {
            *outError = keel::String::from("Failed to write exported figure file to disk");
        }
        return ok;
    }

    keel::Array<guikit::plot::FigureDocument> figs{};
    bool pending = false;
    if (!source.QueryFigureDocument(m_rootUri.as_ref(), m_path.as_ref(), figs, pending) || figs.empty()) {
        if (outError) *outError = keel::String::from("Active node does not contain a figure scene");
        return false;
    }

    guikit::plot::InMemoryFigureHost tempHost{};
    guikit::plot::FigureDocument& slot = tempHost.AddFigure(figs[0].name.as_ref());
    const keel::i32 assignedId = slot.figNodeId;
    const keel::i32 origNum = figs[0].figNumber > 0 ? figs[0].figNumber : slot.figNumber;
    slot = keel::move(figs[0]);
    slot.figNodeId = assignedId;
    slot.figNumber = origNum;
    slot.CaptureBaselineIfNeeded();
    slot.TouchGeneration();

    if (!tempHost.TryGetFigureScene(assignedId, tempHost.SceneGeneration(), sceneArena, scene)) {
        if (outError) *outError = keel::String::from("Failed to build figure scene");
        return false;
    }
    const bool ok = asSvg
        ? guikit::plot::FigureExporter::SaveSvgToFile(scene, destPath, widthPx, heightPx)
        : guikit::plot::FigureExporter::SavePngToFile(scene, destPath, widthPx, heightPx);
    if (!ok && outError) {
        *outError = keel::String::from("Failed to write exported figure file to disk");
    }
    return ok;
}

bool DataInspector::ExportFigurePng(
    IInspectSource& source,
    keel::StringRef destPngPath,
    keel::u32 widthPx,
    keel::u32 heightPx,
    keel::String* outError
) {
    return ExportFigureImpl(source, destPngPath, false, widthPx, heightPx, outError);
}

bool DataInspector::ExportFigureSvg(
    IInspectSource& source,
    keel::StringRef destSvgPath,
    keel::u32 widthPx,
    keel::u32 heightPx,
    keel::String* outError
) {
    return ExportFigureImpl(source, destSvgPath, true, widthPx, heightPx, outError);
}

bool DataInspector::ExportSignalWav(
    IInspectSource& source,
    keel::StringRef destWavPath,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    InspectNodeSnapshot snap{};
    bool pending = false;
    if (!source.QueryNode(m_rootUri.as_ref(), m_path.as_ref(), snap, pending) ||
        !snap.ok || !snap.CanViewAs(InspectViewMask::Signal) ||
        snap.signal.totalFrames == 0u || snap.signal.channels == 0u) {
        if (outError) *outError = keel::String::from("Active node does not expose audio/signal samples");
        return false;
    }

    const keel::f64 rateF = snap.signal.sampleRate > 1.0 ? snap.signal.sampleRate : 48000.0;
    const keel::u32 sampleRateHz = keel::as<keel::u32>(keel::clamp(keel::round(rateF), 1.0, 384000.0));
    const keel::u32 channels = snap.signal.channels > 64u ? 64u : snap.signal.channels;

    keel::u64 startFrame = 0u;
    keel::u64 endFrame = snap.signal.totalFrames;
    if (m_signal) {
        const auto& sel = m_signal->Selection();
        if (sel.active && sel.DurationSec() > 0.005) {
            const keel::u64 s0 = keel::as<keel::u64>(keel::max(0.0, sel.MinTimeSec() * rateF));
            const keel::u64 s1 = keel::as<keel::u64>(keel::max(0.0, sel.MaxTimeSec() * rateF));
            if (s1 > s0 && s0 < snap.signal.totalFrames) {
                startFrame = s0;
                endFrame = s1 <= snap.signal.totalFrames ? s1 : snap.signal.totalFrames;
            }
        }
    }
    if (endFrame <= startFrame) {
        if (outError) *outError = keel::String::from("Selected signal range is empty");
        return false;
    }

    const keel::u64 bytesPerFrame = keel::as<keel::u64>(channels) * 4ULL;
    const keel::u64 maxRiffFrames = (0xFFFFFFFFULL - 36ULL) / bytesPerFrame;
    keel::u64 framesToWrite = endFrame - startFrame;
    if (framesToWrite > maxRiffFrames) {
        framesToWrite = maxRiffFrames;
    }
    const keel::u32 dataBytes = keel::as<keel::u32>(framesToWrite * bytesPerFrame);
    const keel::u16 blockAlign = keel::as<keel::u16>(channels * 4u);
    const keel::u32 byteRate = sampleRateHz * keel::as<keel::u32>(blockAlign);

    auto fileRes = keel::File::open(destWavPath, keel::FileMode::Write);
    if (!fileRes) {
        if (outError) *outError = keel::String::from("Failed to open destination WAV file for writing");
        return false;
    }
    keel::File file = keel::move(fileRes.value());

    keel::u8 hdr[44]{};
    hdr[0] = 'R'; hdr[1] = 'I'; hdr[2] = 'F'; hdr[3] = 'F';
    WriteLe32(hdr + 4, 36u + dataBytes);
    hdr[8] = 'W'; hdr[9] = 'A'; hdr[10] = 'V'; hdr[11] = 'E';
    hdr[12] = 'f'; hdr[13] = 'm'; hdr[14] = 't'; hdr[15] = ' ';
    WriteLe32(hdr + 16, 16u);
    WriteLe16(hdr + 20, 3u); // WAVE_FORMAT_IEEE_FLOAT
    WriteLe16(hdr + 22, keel::as<keel::u16>(channels));
    WriteLe32(hdr + 24, sampleRateHz);
    WriteLe32(hdr + 28, byteRate);
    WriteLe16(hdr + 32, blockAlign);
    WriteLe16(hdr + 34, 32u);
    hdr[36] = 'd'; hdr[37] = 'a'; hdr[38] = 't'; hdr[39] = 'a';
    WriteLe32(hdr + 40, dataBytes);
    file.write(keel::ByteRef(hdr, 44u));

    constexpr keel::u32 kChunkFrames = 16384u;
    keel::Array<keel::f32> interleaved{};
    keel::u64 cursor = startFrame;
    keel::u64 remaining = framesToWrite;
    while (remaining > 0u) {
        const keel::u32 req = remaining > kChunkFrames ? kChunkFrames : keel::as<keel::u32>(remaining);
        InspectSignalWindow win{};
        if (!source.QuerySignalWindow(m_rootUri.as_ref(), m_path.as_ref(), cursor, req, win, pending) ||
            win.frameCount == 0u) {
            if (outError) *outError = keel::String::from("Failed to read audio samples during WAV export");
            return false;
        }
        const keel::u32 got = win.frameCount <= req ? win.frameCount : req;
        interleaved.resize(keel::as<keel::usize>(got) * channels, 0.0f);
        const keel::u32 availCh = win.channels < channels ? win.channels : channels;
        for (keel::u32 f = 0u; f < got; ++f) {
            for (keel::u32 ch = 0u; ch < availCh; ++ch) {
                const keel::usize srcIdx = keel::as<keel::usize>(ch) * win.frameCount + f;
                if (srcIdx < win.planarSamples.size()) {
                    interleaved[keel::as<keel::usize>(f) * channels + ch] = win.planarSamples[srcIdx];
                }
            }
        }
        file.write(keel::ByteRef(
            reinterpret_cast<const keel::u8*>(interleaved.data()),
            interleaved.size() * sizeof(keel::f32)
        ));
        cursor += got;
        remaining -= got;
    }

    if (!file.close().is_ok()) {
        if (outError) *outError = keel::String::from("Failed to finalize WAV file on disk");
        return false;
    }
    return true;
}

bool DataInspector::ExportMetadataJson(
    IInspectSource& source,
    keel::StringRef destJsonPath,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    InspectNodeSnapshot snap{};
    bool pending = false;
    if (!source.QueryNode(m_rootUri.as_ref(), m_path.as_ref(), snap, pending) || !snap.ok) {
        if (outError) *outError = keel::String::from("Failed to read node metadata");
        return false;
    }

    keel::String json{};
    json.append("{\n  \"title\": ");
    AppendJsonEscaped(json, snap.title.as_ref());
    json.append(",\n  \"format\": ");
    AppendJsonEscaped(json, snap.formatBadge.as_ref());
    json.append(",\n  \"subtitle\": ");
    AppendJsonEscaped(json, snap.subtitle.as_ref());
    json.append(",\n  \"attributes\": [");
    for (keel::usize i = 0u; i < snap.attributes.size(); ++i) {
        const auto& a = snap.attributes[i];
        json.append(i == 0u ? "\n    {" : ",\n    {");
        if (!a.tagText.empty()) {
            json.append("\"tag\": ");
            AppendJsonEscaped(json, a.tagText.as_ref());
            json.append(", ");
        }
        json.append("\"key\": ");
        AppendJsonEscaped(json, a.key.as_ref());
        if (!a.vrText.empty()) {
            json.append(", \"type\": ");
            AppendJsonEscaped(json, a.vrText.as_ref());
        }
        json.append(", \"value\": ");
        AppendJsonEscaped(json, a.valueText.as_ref());
        json.push_back('}');
    }
    if (!snap.attributes.empty()) {
        json.append("\n  ");
    }
    json.append("]\n}\n");

    if (!keel::fs_write_file(
            destJsonPath,
            keel::ByteRef(reinterpret_cast<const keel::u8*>(json.data()), json.size())
        ).is_ok()) {
        if (outError) *outError = keel::String::from("Failed to write metadata JSON file to disk");
        return false;
    }
    return true;
}

bool DataInspector::ExportRawBytes(
    IInspectSource& source,
    keel::StringRef destFilePath,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    ScopedSyncSource sync(source);

    constexpr keel::u32 kChunkBytes = 65536u;
    InspectByteWindow firstWin{};
    bool pending = false;
    if (!source.QueryByteWindow(m_rootUri.as_ref(), m_path.as_ref(), 0u, kChunkBytes, firstWin, pending)) {
        if (outError) *outError = keel::String::from("Active node does not expose a raw byte stream");
        return false;
    }

    auto fileRes = keel::File::open(destFilePath, keel::FileMode::Write);
    if (!fileRes) {
        if (outError) *outError = keel::String::from("Failed to open destination file for writing");
        return false;
    }
    keel::File file = keel::move(fileRes.value());

    if (!firstWin.bytes.empty()) {
        file.write(firstWin.bytes.as_ref());
    }
    keel::u64 cursor = firstWin.bytes.size();
    const keel::u64 total = firstWin.totalBytes;
    while (cursor < total) {
        const keel::u64 rem = total - cursor;
        const keel::u32 req = rem > kChunkBytes ? kChunkBytes : keel::as<keel::u32>(rem);
        InspectByteWindow win{};
        if (!source.QueryByteWindow(m_rootUri.as_ref(), m_path.as_ref(), cursor, req, win, pending) ||
            win.bytes.empty()) {
            if (outError) *outError = keel::String::from("Failed to read byte stream during raw export");
            return false;
        }
        file.write(win.bytes.as_ref());
        cursor += win.bytes.size();
    }

    if (!file.close().is_ok()) {
        if (outError) *outError = keel::String::from("Failed to finalize raw binary file on disk");
        return false;
    }
    return true;
}

bool DataInspector::SaveCopyAs(
    IInspectSource& source,
    keel::StringRef destFilePath,
    keel::String* outError
) {
    if (!HasTarget()) {
        if (outError) *outError = keel::String::from("No active target selected");
        return false;
    }
    if (m_textSession.IsLoaded() && !m_textSession.IsWindowed()) {
        const keel::StringRef utf8 = m_textSession.FlatUtf8();
        if (!keel::fs_write_file(
                destFilePath,
                keel::ByteRef(reinterpret_cast<const keel::u8*>(utf8.data()), utf8.size())
            ).is_ok()) {
            if (outError) *outError = keel::String::from("Failed to save document copy to disk");
            return false;
        }
        return true;
    }
    return ExportRawBytes(source, destFilePath, outError);
}

void DataInspector::Render(
    Context& ui,
    IInspectSource& source,
    const DataInspectorOptions& opts
) {
    SyncSnapshot(ui, source);

    ZoneOptions zOpts{};
    if (opts.findBarMode != FindBarMode::Auto) {
        zOpts.findBarMode = opts.findBarMode;
    }
    if (opts.findBarPosition != FindBarPosition::Auto) {
        zOpts.findBarPosition = opts.findBarPosition;
    }
    auto findZone = ui.Zone(zOpts);
    keel::discard(findZone);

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

    if (opts.showNavigationBar) {
        auto navRow = Row(ui, {
            .gap = 6.0f,
            .padding = Padding::Symmetric(8.0f, 5.0f),
            .align = Alignment::Center,
            .width = SizeMode::Stretch,
            .height = SizeMode::Fit
        });
        keel::discard(navRow);
        RenderNavigationControls(ui, source, opts);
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

    if (opts.showNavigationBar) {
        Separator(ui);
    }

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
            Container().SetActiveTab(IsMetaViewActive() ? ContainerInspectorTab::Meta : ContainerInspectorTab::Nodes);
            Container().Render(
                ui,
                m_snapshot,
                [&](const InspectStep& step) { drillStep = step.Clone(); },
                false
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
        case InspectNodeKind::Table: {
            keel::Optional<InspectStep> drillCellStep{};
            Tensor().Render(
                ui,
                source,
                m_rootUri.as_ref(),
                m_path.as_ref(),
                m_snapshot.tensor,
                true,
                [&](const InspectStep& step) { drillCellStep = step.Clone(); }
            );
            if (drillCellStep.has_value()) {
                if (m_snapshot.tensor.Numel() == 1u && m_snapshot.CanViewAs(InspectViewMask::Text)) {
                    m_viewMode = InspectViewMode::Text;
                } else {
                    keel::Array<InspectStep> nextPath = CloneInspectPath(m_path.as_ref());
                    nextPath.push_back(drillCellStep.value().Clone());
                    const keel::String root = m_rootUri.clone();
                    RequestTarget(root.as_ref(), nextPath.as_ref());
                }
            }
            break;
        }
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
