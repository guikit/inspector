#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/formats/format_common.hpp"

#include "keel/atomic.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/smart_ptr.h"
#include "keel/sync.h"
#include "keel/thread.h"

namespace guikit::inspector {

namespace detail {

char AsciiLower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? keel::as<char>(c - 'A' + 'a') : c;
}

keel::String LowerExtension(keel::StringRef path) {
    keel::StringRef ext = keel::path_extension(path);
    if (ext.empty() && !path.empty()) {
        const bool hasSep = (path.find('/') != keel::StringRef::npos) ||
                            (path.find('\\') != keel::StringRef::npos);
        if (!hasSep) {
            if (path[0] == '.' && path.find('.', 1u) == keel::StringRef::npos) {
                ext = path.substr(1u);
            } else if (path.find('.') == keel::StringRef::npos) {
                ext = path;
            }
        }
    }
    if (!ext.empty() && ext[0] == '.') {
        ext = ext.substr(1u);
    }
    keel::String out{};
    out.reserve(ext.size());
    for (keel::usize i = 0u; i < ext.size(); ++i) {
        out.push_back(AsciiLower(ext[i]));
    }
    return out;
}

keel::String UpperBadge(keel::StringRef s) {
    keel::String out = keel::String::from(s);
    for (keel::usize i = 0u; i < out.size(); ++i) {
        if (out[i] >= 'a' && out[i] <= 'z') {
            out[i] = keel::as<char>(out[i] - 'a' + 'A');
        }
    }
    return out;
}

keel::String BuildSingleLineTextPreview(keel::StringRef utf8, keel::usize maxBytes) {
    keel::String out{};
    const keel::StringRef trimmed = utf8.trim();
    if (trimmed.empty()) {
        return out;
    }
    out.reserve(maxBytes + 4u);
    bool prevSpace = false;
    bool truncated = false;
    for (keel::usize i = 0u; i < trimmed.size(); ++i) {
        const char ch = trimmed[i];
        const bool isWs = (ch == '\r' || ch == '\n' || ch == '\t' || ch == ' ');
        if (isWs) {
            if (!prevSpace && !out.empty()) {
                if (out.size() + 1u > maxBytes) {
                    truncated = true;
                    break;
                }
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        prevSpace = false;
        if (out.size() + 1u > maxBytes) {
            truncated = true;
            break;
        }
        out.push_back(ch);
    }
    // Step back across trailing incomplete UTF-8 continuation/lead bytes if truncated mid-codepoint
    if (truncated && !out.empty()) {
        while (!out.empty() && (keel::as<keel::u8>(out.back()) & 0xC0u) == 0x80u) {
            out.pop_back();
        }
        if (!out.empty() && (keel::as<keel::u8>(out.back()) & 0x80u) != 0u) {
            out.pop_back();
        }
        out.append("...");
    }
    return out;
}

void PushAttr(
    keel::Array<InspectAttribute>& attrs,
    keel::StringRef key,
    keel::StringRef value,
    keel::StringRef vr,
    keel::StringRef tag
) {
    InspectAttribute a{};
    a.key = keel::String::from(key);
    a.valueText = keel::String::from(value);
    if (!vr.empty()) a.vrText = keel::String::from(vr);
    if (!tag.empty()) a.tagText = keel::String::from(tag);
    attrs.push_back(keel::move(a));
}

DetectedFormat DetectTargetFormat(
    keel::StringRef pathOrName,
    keel::ByteRef magicPrefix,
    keel::FileTypeInfo& outTypeInfo
) noexcept {
    outTypeInfo = keel::sniff_file_type(pathOrName, magicPrefix);
    const keel::String ext = LowerExtension(pathOrName);

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    if (!magicPrefix.empty() && (ext == "dcm" || ext == "dicom" || magicPrefix.size() >= 132u)) {
        if (keel::dicom::is_dicom_bytes(magicPrefix)) {
            outTypeInfo.category = keel::FileCategory::Medical;
            outTypeInfo.format = keel::FileFormat::Dicom;
            return DetectedFormat::Dicom;
        }
    }
#endif

    // XLS/XLSX check MUST precede generic ZIP archive detection (since XLSX is an OOXML ZIP!)
#if defined(GUIKIT_INSPECTOR_HAS_XLS)
    if (ext == "xls" || ext == "xlsx" ||
        outTypeInfo.format == keel::FileFormat::Xls ||
        outTypeInfo.format == keel::FileFormat::Xlsx) {
        return DetectedFormat::Xls;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
    if (ext == "fig" || outTypeInfo.format == keel::FileFormat::Fig) {
        return DetectedFormat::Fig;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    if (outTypeInfo.format == keel::FileFormat::Zip ||
        outTypeInfo.format == keel::FileFormat::Tar ||
        outTypeInfo.format == keel::FileFormat::TarGz ||
        outTypeInfo.format == keel::FileFormat::TarLz4 ||
        outTypeInfo.format == keel::FileFormat::TarXz ||
        outTypeInfo.format == keel::FileFormat::SevenZip ||
        ext == "zip" || ext == "tar" || ext == "tgz" || ext == "txz" || ext == "7z") {
        return DetectedFormat::Archive;
    }
    if (!magicPrefix.empty()) {
        const auto af = keel::archive::sniff_archive_format(magicPrefix, pathOrName);
        if (af != keel::archive::ArchiveFormat::Unknown) {
            return DetectedFormat::Archive;
        }
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (outTypeInfo.format == keel::FileFormat::Mat || ext == "mat") {
        return DetectedFormat::Mat;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    if (outTypeInfo.format == keel::FileFormat::Hdf5 ||
        ext == "h5" || ext == "hdf5" || ext == "he5" || ext == "nde" || ext == "nc") {
        return DetectedFormat::Hdf5;
    }
    if (!magicPrefix.empty() && keel::hdf5::File::is_hdf5(magicPrefix)) {
        return DetectedFormat::Hdf5;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    if (outTypeInfo.category == keel::FileCategory::Audio ||
        (!magicPrefix.empty() &&
         keel::audiofile::sniff_audio_format(magicPrefix) != keel::audiofile::AudioFormat::Unknown)) {
        return DetectedFormat::Audio;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
    if (outTypeInfo.format != keel::FileFormat::Svg &&
        (outTypeInfo.category == keel::FileCategory::Image ||
         (!magicPrefix.empty() &&
          keel::imagefile::sniff_image_format(magicPrefix) != keel::imagefile::ImageFormat::Unknown))) {
        return DetectedFormat::Image;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    if (outTypeInfo.format == keel::FileFormat::Dicom || ext == "dcm" || ext == "dicom" || ext == "ima") {
        return DetectedFormat::Dicom;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_CSV)
    if (outTypeInfo.format == keel::FileFormat::Csv || outTypeInfo.format == keel::FileFormat::Tsv ||
        ext == "csv" || ext == "tsv") {
        return DetectedFormat::Csv;
    }
#endif

    if (outTypeInfo.format == keel::FileFormat::Json ||
        outTypeInfo.format == keel::FileFormat::Jsonc ||
        outTypeInfo.format == keel::FileFormat::GeoJson ||
        ext == "json" || ext == "jsonc" || ext == "geojson") {
        return DetectedFormat::Json;
    }

    if (outTypeInfo.format == keel::FileFormat::Xml ||
        outTypeInfo.format == keel::FileFormat::Svg ||
        outTypeInfo.format == keel::FileFormat::Bpmn ||
        ext == "xml" || ext == "svg" || ext == "bpmn" || ext == "xsd" || ext == "csproj" || ext == "vcxproj") {
        return DetectedFormat::Xml;
    }

    if (outTypeInfo.category == keel::FileCategory::Markdown ||
        ext == "md" || ext == "markdown" || ext == "mdx") {
        return DetectedFormat::Markdown;
    }

    if (outTypeInfo.is_text_like()) {
        return DetectedFormat::Text;
    }

    if (!magicPrefix.empty()) {
        const auto enc = keel::detect_text_encoding(magicPrefix);
        if (enc.is_text() && !outTypeInfo.is_executable()) {
            return DetectedFormat::Text;
        }
    }

    return DetectedFormat::Binary;
}

bool EnsureAllTargetBytes(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader
) {
    if (target.hasFullBytesInMemory) {
        return true;
    }
    if (!target.isDiskFile || target.diskPath.empty()) {
        return false;
    }
    auto res = virtualReader
        ? virtualReader(target.diskPath.as_ref())
        : keel::fs_read_file(target.diskPath.as_ref());
    if (!res) {
        return false;
    }
    target.inMemoryBytes = keel::move(res.value());
    target.hasFullBytesInMemory = true;
    target.totalByteSize = keel::as<keel::u64>(target.inMemoryBytes.size());
    return true;
}

} // namespace detail

namespace {

void CloneTensorTile(const InspectTensorTile& src, InspectTensorTile& dst) {
    dst.startRow = src.startRow;
    dst.startCol = src.startCol;
    dst.rowCount = src.rowCount;
    dst.colCount = src.colCount;
    dst.isComplex = src.isComplex;
    dst.hasStrings = src.hasStrings;
    dst.realValues = src.realValues.clone();
    dst.imagValues = src.imagValues.clone();
    dst.stringValues.clear();
    dst.stringValues.reserve(src.stringValues.size());
    for (keel::usize i = 0u; i < src.stringValues.size(); ++i) {
        dst.stringValues.push_back(src.stringValues[i].clone());
    }
    dst.rowNames.clear();
    dst.rowNames.reserve(src.rowNames.size());
    for (keel::usize i = 0u; i < src.rowNames.size(); ++i) {
        dst.rowNames.push_back(src.rowNames[i].clone());
    }
}

void CloneImagePlane(const InspectImagePlane& src, InspectImagePlane& dst) {
    dst.pageIndex = src.pageIndex;
    dst.width = src.width;
    dst.height = src.height;
    dst.channels = src.channels;
    dst.sampleFormat = src.sampleFormat;
    dst.generation = src.generation;
    dst.dataMin = src.dataMin;
    dst.dataMax = src.dataMax;
    dst.u8Pixels = src.u8Pixels.clone();
    dst.u16Pixels = src.u16Pixels.clone();
    dst.f32Pixels = src.f32Pixels.clone();
}

void CloneTextPayload(const InspectTextPayload& src, InspectTextPayload& dst) {
    dst.utf8Text = src.utf8Text.clone();
    dst.encoding = src.encoding;
    dst.eol = src.eol;
    dst.hasBom = src.hasBom;
    dst.writable = src.writable;
    dst.isWindowed = src.isWindowed;
    dst.windowOffset = src.windowOffset;
    dst.totalBytes = src.totalBytes;
}

void CloneByteWindow(const InspectByteWindow& src, InspectByteWindow& dst) {
    dst.offset = src.offset;
    dst.totalBytes = src.totalBytes;
    dst.bytes = src.bytes.clone();
}

void CloneFiguresList(
    keel::ArrayRef<guikit::plot::FigureDocument> src,
    keel::Array<guikit::plot::FigureDocument>& dst
) {
    dst.clear();
    dst.reserve(src.size());
    for (keel::usize i = 0u; i < src.size(); ++i) {
        dst.push_back(CloneFigureDocument(src[i]));
    }
}

} // namespace

// ============================================================================
// FileInspectSource Implementation (Lock-Free UI Cache + Per-Target I/O Mutex)
// ============================================================================

struct FileInspectSource::Impl {
    static constexpr keel::usize kMaxCachedTargets = 16u;
    static constexpr keel::usize kMaxCachedNodes = 64u;
    static constexpr keel::usize kMaxCachedTiles = 48u;
    static constexpr keel::usize kMaxCachedWindows = 12u;
    static constexpr keel::usize kMaxCachedPlanes = 16u;
    static constexpr keel::usize kMaxCachedFigures = 8u;
    static constexpr keel::usize kMaxCachedTexts = 12u;
    static constexpr keel::usize kMaxCachedByteWindows = 32u;

    struct CachedNode {
        keel::String key{};
        InspectNodeSnapshot snapshot{};
    };

    struct CachedTile {
        keel::String key{};
        bool ok = false;
        InspectTensorTile tile{};
    };

    struct CachedStats {
        keel::String key{};
        bool ok = false;
        InspectTensorStats stats{};
    };

    struct CachedWindow {
        keel::String key{};
        bool ok = false;
        InspectSignalWindow window{};
    };

    struct CachedPlane {
        keel::String key{};
        bool ok = false;
        InspectImagePlane plane{};
    };

    struct CachedFigure {
        keel::String key{};
        bool ok = false;
        keel::Array<guikit::plot::FigureDocument> figures{};
    };

    struct CachedText {
        keel::String key{};
        bool ok = false;
        InspectTextPayload payload{};
    };

    struct CachedByteWindow {
        keel::String key{};
        bool ok = false;
        InspectByteWindow window{};
    };

    enum class JobKind : keel::u8 {
        Node = 0u,
        Tile,
        Stats,
        Window,
        Plane,
        Figure,
        Text,
        ByteWindow
    };

    struct Job {
        JobKind kind = JobKind::Node;
        keel::String jobKey{};
        keel::String rootUri{};
        keel::Array<InspectStep> path{};
        InspectSliceSpec slice{};
        keel::u64 startRow = 0u;
        keel::u64 startCol = 0u;
        keel::u32 rowCount = 0u;
        keel::u32 colCount = 0u;
        keel::u64 startFrame = 0u;
        keel::u32 frameCount = 0u;
        keel::u32 pageIndex = 0u;
        keel::u64 windowOffset = 0u;
        keel::u32 maxBytes = 0u;
    };

    using WakeFn = keel::Function<void()>;

    /// Fast cache & job-queue mutex — NEVER held during disk I/O, decompression, or parsing!
    mutable keel::Mutex cacheMutex{};
    keel::CondVar cv{};
    keel::Thread worker{};
    bool asyncEnabled = false;
    bool stopWorker = false;
    keel::Arc<VirtualFileReader> virtualReaderArc{};
    keel::Arc<WakeFn> wakeCallbackArc{};
    const VirtualFileReader emptyVirtualReader{};

    keel::Atomic<keel::u32> dirtyFlag{0u};
    keel::u64 generation = 1u;
    keel::u64 invalidationEpoch = 1u;

    keel::Array<keel::Arc<detail::LoadedTarget>> targets{};
    keel::Array<CachedNode> nodeCache{};
    keel::Array<CachedTile> tileCache{};
    keel::Array<CachedStats> statsCache{};
    keel::Array<CachedWindow> windowCache{};
    keel::Array<CachedPlane> planeCache{};
    keel::Array<CachedFigure> figureCache{};
    keel::Array<CachedText> textCache{};
    keel::Array<CachedByteWindow> byteCache{};
    keel::Array<Job> jobQueue{};
    keel::Array<keel::String> inFlightKeys{};

    explicit Impl(bool wantAsync) {
        if (wantAsync) {
            StartWorker();
        }
    }

    ~Impl() noexcept {
        StopWorker();
    }

    const VirtualFileReader& EffectiveReader(const keel::Arc<VirtualFileReader>& vr) const noexcept {
        return (vr && *vr) ? *vr : emptyVirtualReader;
    }

    void StartWorker() {
        keel::LockGuard lock(cacheMutex);
        if (worker.joinable()) {
            asyncEnabled = true;
            return;
        }
        stopWorker = false;
        auto res = keel::Thread::spawn([this]() { WorkerLoop(); }, "guikit_inspect_io");
        if (res) {
            worker = keel::move(res.value());
            asyncEnabled = true;
        } else {
            asyncEnabled = false;
        }
    }

    void StopWorker() noexcept {
        {
            keel::LockGuard lock(cacheMutex);
            stopWorker = true;
            jobQueue.clear();
            inFlightKeys.clear();
            asyncEnabled = false;
        }
        cv.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
    }

    void WorkerLoop() {
        for (;;) {
            Job job{};
            keel::Arc<VirtualFileReader> vrSnap{};
            keel::u64 genSnap = 0u;
            keel::u64 epochBefore = 0u;
            {
                keel::UniqueLock<keel::Mutex> ulock(cacheMutex);
                cv.wait(ulock, [this]() noexcept { return stopWorker || !jobQueue.empty(); });
                if (stopWorker) {
                    return;
                }
                job = keel::move(jobQueue[0]);
                jobQueue.erase(0u);
                vrSnap = virtualReaderArc;
                genSnap = generation;
                epochBefore = invalidationEpoch;
            }

            // Execute ALL heavy disk I/O, decompression, archive extraction, and parsing OUTSIDE `cacheMutex`!
            ExecuteJobUnlocked(job, EffectiveReader(vrSnap), genSnap, epochBefore);
        }
    }

    bool IsInFlightLocked(keel::StringRef key) const noexcept {
        for (keel::usize i = 0u; i < inFlightKeys.size(); ++i) {
            if (inFlightKeys[i].as_ref() == key) {
                return true;
            }
        }
        return false;
    }

    void EnqueueJobLocked(Job job) {
        if (IsInFlightLocked(job.jobKey.as_ref())) {
            return;
        }
        inFlightKeys.push_back(job.jobKey.clone());
        jobQueue.push_back(keel::move(job));
        cv.notify_one();
    }

    static void OpenTargetPayload(
        detail::LoadedTarget& t,
        const VirtualFileReader& vr
    ) {
        keel::Array<keel::u8> magicBuf{};
        keel::ByteRef magicRef{};

        if (t.hasFullBytesInMemory) {
            t.totalByteSize = keel::as<keel::u64>(t.inMemoryBytes.size());
            const keel::usize n = t.inMemoryBytes.size() < 4096u ? t.inMemoryBytes.size() : 4096u;
            magicRef = keel::ByteRef(t.inMemoryBytes.data(), n);
        } else if (vr) {
            auto bytesRes = vr(t.diskPath.as_ref());
            if (!bytesRes) {
                t.ok = false;
                t.errorMsg = keel::format("Failed to read '{}'", t.diskPath.as_ref());
                return;
            }
            t.inMemoryBytes = keel::move(bytesRes.value());
            t.hasFullBytesInMemory = true;
            t.totalByteSize = keel::as<keel::u64>(t.inMemoryBytes.size());
            const keel::usize n = t.inMemoryBytes.size() < 4096u ? t.inMemoryBytes.size() : 4096u;
            magicRef = keel::ByteRef(t.inMemoryBytes.data(), n);
        } else {
            auto fr = keel::FileReader::open(t.diskPath.as_ref());
            if (!fr) {
                t.ok = false;
                t.errorMsg = keel::format("Cannot open file '{}'", t.diskPath.as_ref());
                return;
            }
            t.totalByteSize = fr.value().size();
            magicBuf.resize(4096u);
            auto nRes = fr.value().read_at(0u, keel::MutByteRef(magicBuf.data(), magicBuf.size()));
            const keel::usize got = nRes ? nRes.value() : 0u;
            magicRef = keel::ByteRef(magicBuf.data(), got);
        }

        t.kind = detail::DetectTargetFormat(t.displayName.as_ref(), magicRef, t.typeInfo);

#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE) && defined(GUIKIT_INSPECTOR_HAS_MATFILE)
        if (t.kind == detail::DetectedFormat::Mat) {
            const bool isFig = t.hasFullBytesInMemory
                ? keel::figfile::is_fig_bytes(t.inMemoryBytes.as_ref())
                : keel::figfile::is_fig_file(t.diskPath.as_ref());
            if (isFig) {
                t.kind = detail::DetectedFormat::Fig;
            }
        }
#endif

        bool opened = false;
        switch (t.kind) {
            case detail::DetectedFormat::Archive:
                opened = detail::OpenArchiveTarget(t);
                break;
            case detail::DetectedFormat::Fig:
                opened = detail::OpenFigTarget(t, vr);
                if (!opened && detail::OpenMatTarget(t)) {
                    t.kind = detail::DetectedFormat::Mat;
                    opened = true;
                }
                break;
            case detail::DetectedFormat::Mat:
                opened = detail::OpenMatTarget(t);
                break;
            case detail::DetectedFormat::Hdf5:
                opened = detail::OpenHdf5Target(t);
                break;
            case detail::DetectedFormat::Json:
                opened = detail::OpenJsonTarget(t, vr);
                break;
            case detail::DetectedFormat::Xml:
                opened = detail::OpenXmlTarget(t, vr);
                break;
            case detail::DetectedFormat::Csv:
                opened = detail::OpenCsvTarget(t, vr);
                break;
            case detail::DetectedFormat::Xls:
                opened = detail::OpenXlsTarget(t, vr);
                break;
            case detail::DetectedFormat::Audio:
                opened = detail::OpenAudioTarget(t);
                break;
            case detail::DetectedFormat::Image:
                opened = detail::OpenImageTarget(t);
                break;
            case detail::DetectedFormat::Dicom:
                opened = detail::OpenDicomTarget(t, vr);
                break;
            case detail::DetectedFormat::Markdown:
                opened = detail::OpenTextOrMarkdownTarget(t, true, vr);
                break;
            case detail::DetectedFormat::Text:
                opened = detail::OpenTextOrMarkdownTarget(t, false, vr);
                break;
            case detail::DetectedFormat::Binary:
                opened = detail::OpenBinaryTarget(t);
                break;
        }
        keel::discard(opened);
    }

    keel::Arc<detail::LoadedTarget> FindCachedTargetLocked(keel::StringRef cacheKey) const noexcept {
        for (keel::usize i = 0u; i < targets.size(); ++i) {
            if (targets[i]->cacheKey.as_ref() == cacheKey) {
                return targets[i];
            }
        }
        return {};
    }

    keel::Arc<detail::LoadedTarget> InsertOrGetTarget(
        keel::Arc<detail::LoadedTarget> candidate,
        const detail::LoadedTarget* protectFromEviction = nullptr
    ) {
        keel::LockGuard lock(cacheMutex);
        if (auto existing = FindCachedTargetLocked(candidate->cacheKey.as_ref())) {
            return existing;
        }
        if (targets.size() >= kMaxCachedTargets) {
            if (protectFromEviction != nullptr && targets[0].get() == protectFromEviction && targets.size() > 1u) {
                targets.erase(1u);
            } else {
                targets.erase(0u);
            }
        }
        targets.push_back(candidate);
        return candidate;
    }

    keel::Arc<detail::LoadedTarget> EnsureRootTargetUnlocked(
        keel::StringRef rootUri,
        const VirtualFileReader& vr
    ) {
        {
            keel::LockGuard lock(cacheMutex);
            if (auto existing = FindCachedTargetLocked(rootUri)) {
                return existing;
            }
        }
        auto t = keel::make_arc<detail::LoadedTarget>();
        t->cacheKey = keel::String::from(rootUri);
        t->diskPath = keel::String::from(rootUri);
        const keel::StringRef base = keel::path_basename(rootUri);
        t->displayName = keel::String::from(base.empty() ? rootUri : base);
        t->isDiskFile = true;
        OpenTargetPayload(*t, vr);
        return InsertOrGetTarget(keel::move(t));
    }

    /// Initializes an in-memory virtual string target (from a drilled table/tensor cell or scalar string dataset),
    /// promoting valid embedded XML or JSON to structured DOM + Text while keeping `Text` as the default representation.
    void OpenVirtualStringTargetPayload(
        detail::LoadedTarget& nt,
        const VirtualFileReader& vr
    ) {
        nt.totalByteSize = keel::as<keel::u64>(nt.inMemoryBytes.size());
        nt.preferTextDefaultKind = true;
        const keel::StringRef raw(
            reinterpret_cast<const char*>(nt.inMemoryBytes.data()),
            nt.inMemoryBytes.size()
        );
        const keel::StringRef trimmed = raw.trim_left();
        if (trimmed.size() >= 2u && trimmed[0] == '<') {
            const char c1 = trimmed[1];
            const bool xmlLead = (c1 == '?' || c1 == '!' ||
                                  (c1 >= 'A' && c1 <= 'Z') ||
                                  (c1 >= 'a' && c1 <= 'z'));
            if (xmlLead) {
                nt.kind = detail::DetectedFormat::Xml;
                if (detail::OpenXmlTarget(nt, vr) && nt.ok && nt.xmlParsed) {
                    nt.typeInfo.badge = "XML";
                    return;
                }
            }
        } else if (!trimmed.empty() && (trimmed[0] == '{' || trimmed[0] == '[')) {
            nt.kind = detail::DetectedFormat::Json;
            if (detail::OpenJsonTarget(nt, vr) && nt.ok && nt.jsonParsed) {
                nt.typeInfo.badge = "JSON";
                return;
            }
        }
        nt.kind = detail::DetectedFormat::Text;
        keel::discard(detail::OpenTextOrMarkdownTarget(nt, false, vr));
        nt.ok = true;
    }

    static bool ReadSingleStringCellLocked(
        detail::LoadedTarget& t,
        keel::ArrayRef<InspectStep> tensorSubPath,
        keel::ArrayRef<keel::u64> coords,
        keel::String& outCellUtf8
    ) {
        outCellUtf8.clear();
        InspectSliceSpec slice{};
        slice.rowDim = 0u;
        slice.colDim = 1u;
        for (keel::usize i = 0u; i < coords.size(); ++i) {
            slice.fixedIndices.push_back(coords[i]);
        }
        const keel::u64 r = !coords.empty() ? coords[0] : 0u;
        const keel::u64 c = coords.size() >= 2u ? coords[1] : 0u;
        InspectTensorTile tile{};
        if (!ComputeTensorTileOnTargetLocked(t, tensorSubPath, slice, r, c, 1u, 1u, 1u, tile)) {
            return false;
        }
        if (!tile.hasStrings || tile.stringValues.empty()) {
            return false;
        }
        outCellUtf8 = tile.stringValues[0].clone();
        return true;
    }

    /// Resolves `(rootUri, path)` across nested `.zip` / `.tar*` / `.7z` archives, scalar HDF5/MAT string
    /// datasets, and `InspectStepKind::Cell` string-cell drill-ins without holding `cacheMutex` during I/O!
    keel::Arc<detail::LoadedTarget> ResolveTargetUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const VirtualFileReader& vr,
        keel::ArrayRef<InspectStep>& outSubPath,
        keel::String& outError
    ) {
        outError.clear();
        keel::Arc<detail::LoadedTarget> cur = EnsureRootTargetUnlocked(rootUri, vr);
        outSubPath = path;
        if (!cur || !cur->ok) {
            if (cur) outError = cur->errorMsg.clone();
            return cur;
        }

        keel::usize depthGuard = 0u;
        while (!outSubPath.empty() && depthGuard < 8u) {
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
            if (cur->kind == detail::DetectedFormat::Archive) {
                keel::usize consumed = 0u;
                keel::usize entryIdx = 0u;
                keel::String entryPath{};
                bool matchedArchiveEntry = false;
                {
                    keel::LockGuard ioLock(cur->ioMutex);
                    matchedArchiveEntry = detail::MatchArchiveFileEntryPrefix(
                        *cur, outSubPath, consumed, entryIdx, entryPath
                    );
                }
                if (!matchedArchiveEntry) {
                    break; // `outSubPath` refers to a folder inside `cur` archive
                }

                const keel::String childCacheKey = keel::format("{}::{}", cur->cacheKey.as_ref(), entryPath.as_ref());
                keel::Arc<detail::LoadedTarget> child{};
                {
                    keel::LockGuard lock(cacheMutex);
                    child = FindCachedTargetLocked(childCacheKey.as_ref());
                }
                if (!child) {
                    keel::Array<keel::u8> extractedBytes{};
                    {
                        keel::LockGuard ioLock(cur->ioMutex);
                        auto extRes = cur->archiveReader.extract(entryIdx);
                        if (!extRes) {
                            outError = keel::format("Failed to extract archive entry '{}'", entryPath.as_ref());
                            return {};
                        }
                        extractedBytes = keel::move(extRes.value());
                    }

                    auto nt = keel::make_arc<detail::LoadedTarget>();
                    nt->cacheKey = childCacheKey.clone();
                    const keel::StringRef base = keel::path_basename(entryPath.as_ref());
                    nt->displayName = keel::String::from(base.empty() ? entryPath.as_ref() : base);
                    nt->isDiskFile = false;
                    nt->inMemoryBytes = keel::move(extractedBytes);
                    nt->hasFullBytesInMemory = true;
                    nt->totalByteSize = keel::as<keel::u64>(nt->inMemoryBytes.size());
                    OpenTargetPayload(*nt, vr);
                    child = InsertOrGetTarget(keel::move(nt), cur.get());
                }

                cur = keel::move(child);
                outSubPath = outSubPath.slice(consumed, outSubPath.size() - consumed);
                if (!cur->ok) {
                    outError = cur->errorMsg.clone();
                    return cur;
                }
                ++depthGuard;
                continue;
            }
#endif

            // Check for `InspectStepKind::Cell` drill-in before or after scalar string promotion
            keel::usize cellStepPos = keel::kInvalidIndex;
            for (keel::usize i = 0u; i < outSubPath.size(); ++i) {
                if (outSubPath[i].kind == InspectStepKind::Cell) {
                    cellStepPos = i;
                    break;
                }
            }

            if (cur->kind == detail::DetectedFormat::Hdf5 ||
                cur->kind == detail::DetectedFormat::Mat ||
                cur->kind == detail::DetectedFormat::Fig) {
                const keel::ArrayRef<InspectStep> prefixForScalar = (cellStepPos != keel::kInvalidIndex)
                    ? outSubPath.slice(0u, cellStepPos)
                    : outSubPath;
                if (!prefixForScalar.empty()) {
                    keel::usize scalarConsumed = 0u;
                    keel::String scalarName{};
                    keel::String scalarUtf8{};
                    keel::Array<InspectAttribute> scalarAttrs{};
                    bool matchedScalar = false;
                    {
                        keel::LockGuard ioLock(cur->ioMutex);
                        if (cur->kind == detail::DetectedFormat::Hdf5) {
                            matchedScalar = detail::MatchHdf5ScalarStringPrefix(
                                *cur, prefixForScalar, scalarConsumed, scalarName, scalarUtf8, scalarAttrs
                            );
                        } else {
                            matchedScalar = detail::MatchMatScalarStringPrefix(
                                *cur, prefixForScalar, scalarConsumed, scalarName, scalarUtf8
                            );
                        }
                    }
                    if (matchedScalar && scalarConsumed > 0u) {
                        const keel::String subKey = FormatInspectPathKey(
                            "", outSubPath.slice(0u, scalarConsumed)
                        );
                        const keel::String childCacheKey = keel::format(
                            "{}::scalar{}", cur->cacheKey.as_ref(), subKey.as_ref()
                        );
                        keel::Arc<detail::LoadedTarget> child{};
                        {
                            keel::LockGuard lock(cacheMutex);
                            child = FindCachedTargetLocked(childCacheKey.as_ref());
                        }
                        if (!child) {
                            auto nt = keel::make_arc<detail::LoadedTarget>();
                            nt->cacheKey = childCacheKey.clone();
                            nt->displayName = scalarName.empty()
                                ? keel::String::from("String")
                                : keel::move(scalarName);
                            nt->isDiskFile = false;
                            nt->inMemoryBytes.resize(scalarUtf8.size());
                            if (!scalarUtf8.empty()) {
                                keel::mem_copy(
                                    nt->inMemoryBytes.data(),
                                    reinterpret_cast<const keel::u8*>(scalarUtf8.data()),
                                    scalarUtf8.size()
                                );
                            }
                            nt->hasFullBytesInMemory = true;
                            nt->inheritedAttrs = keel::move(scalarAttrs);
                            OpenVirtualStringTargetPayload(*nt, vr);
                            child = InsertOrGetTarget(keel::move(nt), cur.get());
                        }
                        cur = keel::move(child);
                        outSubPath = outSubPath.slice(scalarConsumed, outSubPath.size() - scalarConsumed);
                        if (!cur->ok) {
                            outError = cur->errorMsg.clone();
                            return cur;
                        }
                        ++depthGuard;
                        continue;
                    }
                }
            }

            if (cellStepPos != keel::kInvalidIndex) {
                const keel::ArrayRef<InspectStep> tensorPath = outSubPath.slice(0u, cellStepPos);
                const InspectStep& cellStep = outSubPath[cellStepPos];
                const keel::String subKey = FormatInspectPathKey("", outSubPath.slice(0u, cellStepPos + 1u));
                const keel::String childCacheKey = keel::format(
                    "{}::cell{}", cur->cacheKey.as_ref(), subKey.as_ref()
                );
                keel::Arc<detail::LoadedTarget> child{};
                {
                    keel::LockGuard lock(cacheMutex);
                    child = FindCachedTargetLocked(childCacheKey.as_ref());
                }
                if (!child) {
                    keel::String cellUtf8{};
                    bool okCell = false;
                    {
                        keel::LockGuard ioLock(cur->ioMutex);
                        okCell = ReadSingleStringCellLocked(*cur, tensorPath, cellStep.coords.as_ref(), cellUtf8);
                    }
                    if (!okCell) {
                        outError = keel::String::from("Target cell does not contain string data");
                        return {};
                    }
                    auto nt = keel::make_arc<detail::LoadedTarget>();
                    nt->cacheKey = childCacheKey.clone();
                    nt->displayName = !cellStep.name.empty()
                        ? cellStep.name.clone()
                        : keel::String::from("Cell");
                    nt->isDiskFile = false;
                    nt->inMemoryBytes.resize(cellUtf8.size());
                    if (!cellUtf8.empty()) {
                        keel::mem_copy(
                            nt->inMemoryBytes.data(),
                            reinterpret_cast<const keel::u8*>(cellUtf8.data()),
                            cellUtf8.size()
                        );
                    }
                    nt->hasFullBytesInMemory = true;
                    OpenVirtualStringTargetPayload(*nt, vr);
                    child = InsertOrGetTarget(keel::move(nt), cur.get());
                }
                cur = keel::move(child);
                outSubPath = outSubPath.slice(cellStepPos + 1u, outSubPath.size() - (cellStepPos + 1u));
                if (!cur->ok) {
                    outError = cur->errorMsg.clone();
                    return cur;
                }
                ++depthGuard;
                continue;
            }

            break;
        }
        return cur;
    }

    // ------------------------------------------------------------------------
    // Unlocked Compute Operations (acquire ONLY `target->ioMutex`, NEVER `cacheMutex`)
    // ------------------------------------------------------------------------

    InspectNodeSnapshot ComputeNodeUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const VirtualFileReader& vr
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) {
            InspectNodeSnapshot snap{};
            snap.ok = false;
            snap.errorMsg = !err.empty() ? keel::move(err) : keel::String::from("Failed to open target");
            return snap;
        }

        keel::LockGuard ioLock(t->ioMutex);
        if (t->usesMemStore) {
            InspectNodeSnapshot snap{};
            bool dummy = false;
            t->memStore.QueryNode(t->cacheKey.as_ref(), subPath, snap, dummy);
            if (snap.ok && subPath.empty()) {
                snap.viewMask |= InspectViewMask::Hex;
                snap.binary.totalBytes = t->totalByteSize;
                snap.binary.mimeType = keel::String::from(t->typeInfo.mime_type);
                if (t->kind == detail::DetectedFormat::Csv) {
                    snap.viewMask |= InspectViewMask::Text;
                    snap.text.encoding = t->textEnc.encoding;
                    snap.text.eol = t->textEnc.eol;
                    snap.text.hasBom = t->textEnc.bom_bytes > 0u;
                    snap.text.writable = t->isDiskFile && !vr;
                    snap.text.totalBytes = t->totalByteSize;
                    snap.text.lineCount = t->textLineCount;
                    snap.text.languageHint = t->displayName.clone();
                }
            }
            return snap;
        }

        InspectNodeSnapshot snap{};
        switch (t->kind) {
            case detail::DetectedFormat::Archive:
                snap = detail::ComputeArchiveNode(*t, subPath);
                break;
            case detail::DetectedFormat::Fig:
                snap = detail::ComputeFigNode(*t, subPath);
                break;
            case detail::DetectedFormat::Mat:
                snap = detail::ComputeMatNode(*t, subPath);
                break;
            case detail::DetectedFormat::Hdf5:
                snap = detail::ComputeHdf5Node(*t, subPath);
                break;
            case detail::DetectedFormat::Json:
                snap = detail::ComputeJsonNode(*t, subPath);
                break;
            case detail::DetectedFormat::Xml:
                snap = detail::ComputeXmlNode(*t, subPath);
                break;
            case detail::DetectedFormat::Audio:
                snap = detail::ComputeAudioNode(*t);
                break;
            case detail::DetectedFormat::Image:
                snap = detail::ComputeImageNode(*t);
                break;
            case detail::DetectedFormat::Dicom:
                snap = detail::ComputeDicomNode(*t);
                break;
            case detail::DetectedFormat::Markdown:
                snap = detail::ComputeTextOrMarkdownNode(*t, true);
                break;
            case detail::DetectedFormat::Text:
                snap = detail::ComputeTextOrMarkdownNode(*t, false);
                break;
            case detail::DetectedFormat::Binary:
            case detail::DetectedFormat::Csv:
            case detail::DetectedFormat::Xls:
                snap = detail::ComputeBinaryNode(*t);
                break;
        }
        if (t->preferTextDefaultKind && subPath.empty() && snap.ok) {
            for (keel::usize i = 0u; i < t->inheritedAttrs.size(); ++i) {
                snap.attributes.push_back(t->inheritedAttrs[i].Clone());
            }
            if (snap.CanViewAs(InspectViewMask::Text)) {
                snap.kind = InspectNodeKind::Text;
            }
        }
        return snap;
    }

    static bool ComputeImagePlaneOnTargetLocked(
        detail::LoadedTarget& t,
        keel::ArrayRef<InspectStep> subPath,
        keel::u32 pageIndex,
        keel::u64 gen,
        InspectImagePlane& outPlane
    ) {
        if (t.usesMemStore) {
            bool dummy = false;
            return t.memStore.QueryImagePlane(t.cacheKey.as_ref(), subPath, pageIndex, outPlane, dummy);
        }
        if (t.kind == detail::DetectedFormat::Image) {
            return detail::ComputeRasterImagePlane(t, pageIndex, gen, outPlane);
        }
        if (t.kind == detail::DetectedFormat::Dicom) {
            return detail::ComputeDicomImagePlane(t, pageIndex, gen, outPlane);
        }
        if (t.kind == detail::DetectedFormat::Mat ||
            t.kind == detail::DetectedFormat::Fig ||
            t.kind == detail::DetectedFormat::Hdf5) {
            const InspectNodeSnapshot snap = (t.kind == detail::DetectedFormat::Hdf5)
                ? detail::ComputeHdf5Node(t, subPath)
                : detail::ComputeMatNode(t, subPath);
            if (!snap.ok || !snap.CanViewAs(InspectViewMask::Image)) return false;
            const keel::u32 w = snap.image.width;
            const keel::u32 h = snap.image.height;
            const keel::u32 chs = snap.image.channels;
            outPlane = InspectImagePlane{};
            outPlane.pageIndex = 0u;
            outPlane.width = w;
            outPlane.height = h;
            outPlane.channels = chs;
            outPlane.sampleFormat = ImageSampleFormat::Float32;
            outPlane.generation = (gen << 16u) ^ 1u;
            outPlane.f32Pixels.resize(keel::as<keel::usize>(w) * h * chs);

            keel::f32 lo = 1.0e30f;
            keel::f32 hi = -1.0e30f;
            for (keel::u32 ch = 0u; ch < chs; ++ch) {
                InspectSliceSpec sl{};
                sl.rowDim = 0u;
                sl.colDim = 1u;
                sl.fixedIndices.resize(snap.tensor.dims.size());
                if (snap.tensor.dims.size() >= 3u) {
                    sl.fixedIndices[2] = ch;
                }
                InspectTensorTile tile{};
                const bool got = (t.kind == detail::DetectedFormat::Hdf5)
                    ? detail::ComputeHdf5TensorTile(t, subPath, sl, 0u, 0u, h, w, tile)
                    : detail::ComputeMatTensorTile(t, subPath, sl, 0u, 0u, h, w, tile);
                if (!got) return false;
                for (keel::u32 r = 0u; r < tile.rowCount; ++r) {
                    for (keel::u32 c = 0u; c < tile.colCount; ++c) {
                        const keel::f32 v = keel::as<keel::f32>(
                            tile.realValues[keel::as<keel::usize>(r) * tile.colCount + c]
                        );
                        outPlane.f32Pixels[(keel::as<keel::usize>(r) * w + c) * chs + ch] = v;
                        if (v < lo) lo = v;
                        if (v > hi) hi = v;
                    }
                }
            }
            outPlane.dataMin = lo <= hi ? lo : 0.0f;
            outPlane.dataMax = lo <= hi ? hi : 1.0f;
            return true;
        }
        return false;
    }

    static bool ComputeTensorTileOnTargetLocked(
        detail::LoadedTarget& t,
        keel::ArrayRef<InspectStep> subPath,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        keel::u64 gen,
        InspectTensorTile& outTile
    ) {
        if (t.usesMemStore) {
            bool dummy = false;
            return t.memStore.QueryTensorTile(
                t.cacheKey.as_ref(), subPath, slice, startRow, startCol, rowCount, colCount, outTile, dummy
            );
        }

        switch (t.kind) {
            case detail::DetectedFormat::Fig:
            case detail::DetectedFormat::Mat:
                return detail::ComputeMatTensorTile(t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Hdf5:
                return detail::ComputeHdf5TensorTile(t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Json:
                return detail::ComputeJsonTensorTile(t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Audio:
                return detail::ComputeAudioTensorTile(t, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Image:
            case detail::DetectedFormat::Dicom: {
                const keel::u32 page = slice.fixedIndices.size() >= 4u
                    ? keel::as<keel::u32>(slice.fixedIndices[3])
                    : (slice.fixedIndices.size() >= 3u && t.kind == detail::DetectedFormat::Dicom
                           ? keel::as<keel::u32>(slice.fixedIndices[2])
                           : 0u);
                InspectImagePlane plane{};
                if (!ComputeImagePlaneOnTargetLocked(t, subPath, page, gen, plane)) return false;
                const keel::u64 maxRows = slice.rowDim == 0u ? plane.height : plane.width;
                const keel::u64 maxCols = slice.rowDim == 0u ? plane.width : plane.height;
                if (startRow >= maxRows || startCol >= maxCols) {
                    outTile = InspectTensorTile{};
                    return true;
                }
                const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
                const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);
                const keel::u32 ch = (plane.channels > 1u && slice.fixedIndices.size() >= 3u)
                    ? keel::as<keel::u32>(slice.fixedIndices[2] < plane.channels ? slice.fixedIndices[2] : 0u)
                    : 0u;

                outTile = InspectTensorTile{};
                outTile.startRow = startRow;
                outTile.startCol = startCol;
                outTile.rowCount = rCnt;
                outTile.colCount = cCnt;
                outTile.realValues.resize(keel::as<keel::usize>(rCnt) * cCnt);
                for (keel::u32 r = 0u; r < rCnt; ++r) {
                    for (keel::u32 c = 0u; c < cCnt; ++c) {
                        const keel::u64 py = slice.rowDim == 0u ? (startRow + r) : (startCol + c);
                        const keel::u64 px = slice.rowDim == 0u ? (startCol + c) : (startRow + r);
                        const keel::usize idx = (keel::as<keel::usize>(py) * plane.width + keel::as<keel::usize>(px)) *
                            plane.channels + ch;
                        keel::f64 v = 0.0;
                        if (plane.sampleFormat == ImageSampleFormat::Float32 && idx < plane.f32Pixels.size()) {
                            v = keel::as<keel::f64>(plane.f32Pixels[idx]);
                        } else if (plane.sampleFormat == ImageSampleFormat::UInt16 && idx < plane.u16Pixels.size()) {
                            v = keel::as<keel::f64>(plane.u16Pixels[idx]);
                        } else if (idx < plane.u8Pixels.size()) {
                            v = keel::as<keel::f64>(plane.u8Pixels[idx]);
                        }
                        outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] = v;
                    }
                }
                return true;
            }
            default:
                break;
        }
        return false;
    }

    bool ComputeTensorTileUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        const VirtualFileReader& vr,
        keel::u64 gen,
        InspectTensorTile& outTile
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) return false;
        keel::LockGuard ioLock(t->ioMutex);
        return ComputeTensorTileOnTargetLocked(*t, subPath, slice, startRow, startCol, rowCount, colCount, gen, outTile);
    }

    bool ComputeTensorStatsUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        const VirtualFileReader& vr,
        keel::u64 gen,
        InspectTensorStats& outStats
    ) {
        outStats = InspectTensorStats{};
        InspectTensorTile tile{};
        if (!ComputeTensorTileUnlocked(rootUri, path, slice, 0u, 0u, 1024u, 256u, vr, gen, tile)) {
            return false;
        }
        if (tile.hasStrings) {
            return false;
        }
        keel::f64 lo = keel::kInf;
        keel::f64 hi = -keel::kInf;
        keel::f64 mean = 0.0;
        keel::f64 m2 = 0.0;
        keel::u64 finiteCnt = 0u;
        keel::u64 nanCnt = 0u;
        for (keel::usize i = 0u; i < tile.realValues.size(); ++i) {
            const keel::f64 x = tile.realValues[i];
            if (keel::is_nan(x)) {
                ++nanCnt;
                continue;
            }
            if (keel::is_inf(x)) {
                continue;
            }
            ++finiteCnt;
            if (x < lo) lo = x;
            if (x > hi) hi = x;
            const keel::f64 d = x - mean;
            mean += d / keel::as<keel::f64>(finiteCnt);
            m2 += d * (x - mean);
        }
        outStats.valid = finiteCnt > 0u || nanCnt > 0u;
        outStats.finiteCount = finiteCnt;
        outStats.nanCount = nanCnt;
        if (finiteCnt > 0u) {
            outStats.minVal = lo;
            outStats.maxVal = hi;
            outStats.meanVal = mean;
            outStats.stdVal = finiteCnt > 1u ? keel::sqrt(m2 / keel::as<keel::f64>(finiteCnt - 1u)) : 0.0;
        }
        return true;
    }

    bool ComputeSignalWindowUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 startFrame,
        keel::u32 frameCount,
        const VirtualFileReader& vr,
        keel::u64 gen,
        InspectSignalWindow& outWindow
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) return false;

        keel::LockGuard ioLock(t->ioMutex);
        if (t->usesMemStore) {
            bool dummy = false;
            return t->memStore.QuerySignalWindow(t->cacheKey.as_ref(), subPath, startFrame, frameCount, outWindow, dummy);
        }
        if (t->kind == detail::DetectedFormat::Audio) {
            return detail::ComputeAudioSignalWindow(*t, startFrame, frameCount, outWindow);
        }

        InspectNodeSnapshot snap{};
        if (t->kind == detail::DetectedFormat::Hdf5) {
            snap = detail::ComputeHdf5Node(*t, subPath);
        } else if (t->kind == detail::DetectedFormat::Mat || t->kind == detail::DetectedFormat::Fig) {
            snap = detail::ComputeMatNode(*t, subPath);
        } else if (t->kind == detail::DetectedFormat::Json) {
            snap = detail::ComputeJsonNode(*t, subPath);
        }
        if (!snap.ok || !snap.CanViewAs(InspectViewMask::Signal)) return false;

        const auto& dims = snap.tensor.dims;
        const keel::u64 r = dims.size() >= 1u ? dims[0] : 1u;
        const keel::u64 c = dims.size() >= 2u ? dims[1] : 1u;
        const bool rowFrames = r >= c;
        const keel::u64 totalFrames = rowFrames ? r : c;
        const keel::u32 chs = keel::as<keel::u32>(rowFrames ? c : r);
        if (startFrame >= totalFrames || chs == 0u) {
            outWindow = InspectSignalWindow{};
            return true;
        }
        const keel::u32 cnt = keel::as<keel::u32>(
            (startFrame + frameCount > totalFrames) ? (totalFrames - startFrame) : frameCount
        );
        InspectSliceSpec sl{};
        sl.rowDim = rowFrames ? 0u : 1u;
        sl.colDim = rowFrames ? 1u : 0u;
        InspectTensorTile tile{};
        if (!ComputeTensorTileOnTargetLocked(*t, subPath, sl, startFrame, 0u, cnt, chs, gen, tile)) {
            return false;
        }
        outWindow = InspectSignalWindow{};
        outWindow.startFrame = startFrame;
        outWindow.frameCount = tile.rowCount;
        outWindow.channels = tile.colCount;
        outWindow.planarSamples.resize(keel::as<keel::usize>(tile.rowCount) * tile.colCount);
        for (keel::u32 f = 0u; f < tile.rowCount; ++f) {
            for (keel::u32 ch = 0u; ch < tile.colCount; ++ch) {
                outWindow.planarSamples[keel::as<keel::usize>(ch) * tile.rowCount + f] =
                    keel::as<keel::f32>(tile.realValues[keel::as<keel::usize>(f) * tile.colCount + ch]);
            }
        }
        return true;
    }

    bool ComputeImagePlaneUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u32 pageIndex,
        const VirtualFileReader& vr,
        keel::u64 gen,
        InspectImagePlane& outPlane
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) return false;
        keel::LockGuard ioLock(t->ioMutex);
        return ComputeImagePlaneOnTargetLocked(*t, subPath, pageIndex, gen, outPlane);
    }

    bool ComputeFiguresUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const VirtualFileReader& vr,
        keel::Array<guikit::plot::FigureDocument>& outFigures
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) return false;
        keel::LockGuard ioLock(t->ioMutex);
        return detail::QueryTargetFigures(*t, outFigures);
    }

    bool ComputeTextDataUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 windowOffset,
        keel::u32 maxBytes,
        const VirtualFileReader& vr,
        InspectTextPayload& outText
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok || !subPath.empty()) return false;
        keel::LockGuard ioLock(t->ioMutex);
        return detail::QueryTargetTextData(*t, vr, windowOffset, maxBytes, outText);
    }

    bool ComputeByteWindowUnlocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 offset,
        keel::u32 length,
        const VirtualFileReader& vr,
        InspectByteWindow& outWindow
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        keel::Arc<detail::LoadedTarget> t = ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
        if (!t || !t->ok) return false;
        keel::LockGuard ioLock(t->ioMutex);
        return detail::QueryTargetByteWindow(*t, vr, offset, length, outWindow);
    }

    void ClearDerivedCachesLocked() noexcept {
        nodeCache.clear();
        tileCache.clear();
        statsCache.clear();
        windowCache.clear();
        planeCache.clear();
        figureCache.clear();
        textCache.clear();
        byteCache.clear();
    }

    void FinishJobAndNotify(const keel::String& jobKey, keel::u64 epochBefore, auto&& commitFn) {
        keel::Arc<WakeFn> wakeSnap{};
        {
            keel::LockGuard lock(cacheMutex);
            if (invalidationEpoch == epochBefore) {
                commitFn();
            }
            for (keel::usize i = 0u; i < inFlightKeys.size(); ++i) {
                if (inFlightKeys[i] == jobKey) {
                    inFlightKeys.erase(i);
                    break;
                }
            }
            dirtyFlag.store(1u);
            wakeSnap = wakeCallbackArc;
        }
        if (wakeSnap && *wakeSnap) {
            (*wakeSnap)();
        }
    }

    void ExecuteJobUnlocked(
        const Job& job,
        const VirtualFileReader& vr,
        keel::u64 genSnap,
        keel::u64 epochBefore
    ) {
        switch (job.kind) {
            case JobKind::Node: {
                InspectNodeSnapshot snap = ComputeNodeUnlocked(job.rootUri.as_ref(), job.path.as_ref(), vr);
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (nodeCache.size() >= kMaxCachedNodes) nodeCache.erase(0u);
                    CachedNode cn{};
                    cn.key = job.jobKey.clone();
                    cn.snapshot = keel::move(snap);
                    nodeCache.push_back(keel::move(cn));
                });
                break;
            }
            case JobKind::Tile: {
                InspectTensorTile tile{};
                const bool ok = ComputeTensorTileUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.slice,
                    job.startRow, job.startCol, job.rowCount, job.colCount, vr, genSnap, tile
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (tileCache.size() >= kMaxCachedTiles) tileCache.erase(0u);
                    CachedTile ct{};
                    ct.key = job.jobKey.clone();
                    ct.ok = ok;
                    ct.tile = keel::move(tile);
                    tileCache.push_back(keel::move(ct));
                });
                break;
            }
            case JobKind::Stats: {
                InspectTensorStats st{};
                const bool ok = ComputeTensorStatsUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.slice, vr, genSnap, st
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (statsCache.size() >= kMaxCachedNodes) statsCache.erase(0u);
                    CachedStats cs{};
                    cs.key = job.jobKey.clone();
                    cs.ok = ok;
                    cs.stats = st;
                    statsCache.push_back(keel::move(cs));
                });
                break;
            }
            case JobKind::Window: {
                InspectSignalWindow win{};
                const bool ok = ComputeSignalWindowUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.startFrame, job.frameCount, vr, genSnap, win
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (windowCache.size() >= kMaxCachedWindows) windowCache.erase(0u);
                    CachedWindow cw{};
                    cw.key = job.jobKey.clone();
                    cw.ok = ok;
                    cw.window = keel::move(win);
                    windowCache.push_back(keel::move(cw));
                });
                break;
            }
            case JobKind::Plane: {
                InspectImagePlane plane{};
                const bool ok = ComputeImagePlaneUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.pageIndex, vr, genSnap, plane
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (planeCache.size() >= kMaxCachedPlanes) planeCache.erase(0u);
                    CachedPlane cp{};
                    cp.key = job.jobKey.clone();
                    cp.ok = ok;
                    cp.plane = keel::move(plane);
                    planeCache.push_back(keel::move(cp));
                });
                break;
            }
            case JobKind::Figure: {
                keel::Array<guikit::plot::FigureDocument> figs{};
                const bool ok = ComputeFiguresUnlocked(job.rootUri.as_ref(), job.path.as_ref(), vr, figs);
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (figureCache.size() >= kMaxCachedFigures) figureCache.erase(0u);
                    CachedFigure cf{};
                    cf.key = job.jobKey.clone();
                    cf.ok = ok;
                    cf.figures = keel::move(figs);
                    figureCache.push_back(keel::move(cf));
                });
                break;
            }
            case JobKind::Text: {
                InspectTextPayload txt{};
                const bool ok = ComputeTextDataUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.windowOffset, job.maxBytes, vr, txt
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (textCache.size() >= kMaxCachedTexts) textCache.erase(0u);
                    CachedText ctx{};
                    ctx.key = job.jobKey.clone();
                    ctx.ok = ok;
                    ctx.payload = keel::move(txt);
                    textCache.push_back(keel::move(ctx));
                });
                break;
            }
            case JobKind::ByteWindow: {
                InspectByteWindow bw{};
                const bool ok = ComputeByteWindowUnlocked(
                    job.rootUri.as_ref(), job.path.as_ref(), job.windowOffset, job.maxBytes, vr, bw
                );
                FinishJobAndNotify(job.jobKey, epochBefore, [&]() {
                    if (byteCache.size() >= kMaxCachedByteWindows) byteCache.erase(0u);
                    CachedByteWindow cbw{};
                    cbw.key = job.jobKey.clone();
                    cbw.ok = ok;
                    cbw.window = keel::move(bw);
                    byteCache.push_back(keel::move(cbw));
                });
                break;
            }
        }
    }
};

FileInspectSource::FileInspectSource(bool asyncWorker)
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
    : m_impl(keel::make_unique<Impl>(false))
#else
    : m_impl(keel::make_unique<Impl>(asyncWorker))
#endif
{
    keel::discard(asyncWorker);
}

FileInspectSource::~FileInspectSource() noexcept = default;

keel::FileTypeInfo FileInspectSource::ClassifyFile(
    keel::StringRef path,
    keel::ByteRef magicPrefix
) noexcept {
    keel::FileTypeInfo info{};
    keel::discard(detail::DetectTargetFormat(path, magicPrefix, info));
    return info;
}

bool FileInspectSource::IsRichInspectableFile(
    keel::StringRef path,
    keel::ByteRef magicPrefix
) noexcept {
    keel::FileTypeInfo info{};
    const detail::DetectedFormat fmt = detail::DetectTargetFormat(path, magicPrefix, info);
    if (info.is_executable()) {
        return false;
    }
    switch (fmt) {
        case detail::DetectedFormat::Archive:
        case detail::DetectedFormat::Fig:
        case detail::DetectedFormat::Mat:
        case detail::DetectedFormat::Hdf5:
        case detail::DetectedFormat::Json:
        case detail::DetectedFormat::Xml:
        case detail::DetectedFormat::Csv:
        case detail::DetectedFormat::Xls:
        case detail::DetectedFormat::Audio:
        case detail::DetectedFormat::Image:
        case detail::DetectedFormat::Dicom:
        case detail::DetectedFormat::Markdown:
            return true;
        case detail::DetectedFormat::Text:
        case detail::DetectedFormat::Binary:
            return false;
    }
    return false;
}

void FileInspectSource::SetVirtualFileReader(VirtualFileReader reader) {
    keel::LockGuard lock(m_impl->cacheMutex);
    if (reader) {
        m_impl->virtualReaderArc = keel::make_arc<VirtualFileReader>(keel::move(reader));
    } else {
        m_impl->virtualReaderArc = {};
    }
}

void FileInspectSource::SetWakeCallback(keel::Function<void()> onWake) {
    keel::LockGuard lock(m_impl->cacheMutex);
    if (onWake) {
        m_impl->wakeCallbackArc = keel::make_arc<Impl::WakeFn>(keel::move(onWake));
    } else {
        m_impl->wakeCallbackArc = {};
    }
}

void FileInspectSource::SetAsyncEnabled(bool enabled) {
    if (enabled) {
        m_impl->StartWorker();
    } else {
        m_impl->StopWorker();
    }
}

bool FileInspectSource::IsAsyncEnabled() const noexcept {
    keel::LockGuard lock(m_impl->cacheMutex);
    return m_impl->asyncEnabled;
}

void FileInspectSource::InvalidateAll() {
    keel::LockGuard lock(m_impl->cacheMutex);
    m_impl->targets.clear();
    m_impl->ClearDerivedCachesLocked();
    m_impl->jobQueue.clear();
    m_impl->inFlightKeys.clear();
    ++m_impl->invalidationEpoch;
    ++m_impl->generation;
}

void FileInspectSource::InvalidateFile(keel::StringRef path) {
    keel::LockGuard lock(m_impl->cacheMutex);
    const keel::String archivePrefix = keel::format("{}::", path);
    for (keel::usize i = m_impl->targets.size(); i > 0u; --i) {
        const keel::StringRef k = m_impl->targets[i - 1u]->cacheKey.as_ref();
        if (k == path || k.starts_with(archivePrefix.as_ref())) {
            m_impl->targets.erase(i - 1u);
        }
    }
    m_impl->ClearDerivedCachesLocked();
    ++m_impl->invalidationEpoch;
    ++m_impl->generation;
}

bool FileInspectSource::Pump() noexcept {
    if (m_impl->dirtyFlag.exchange(0u) != 0u) {
        keel::LockGuard lock(m_impl->cacheMutex);
        ++m_impl->generation;
        return true;
    }
    return false;
}

keel::u64 FileInspectSource::Generation() const noexcept {
    keel::LockGuard lock(m_impl->cacheMutex);
    return m_impl->generation;
}

bool FileInspectSource::QueryNode(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    InspectNodeSnapshot& outSnapshot,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("N|{}", baseKey.as_ref());

    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->nodeCache.size(); ++i) {
            if (m_impl->nodeCache[i].key == jobKey) {
                outPending = false;
                outSnapshot = m_impl->nodeCache[i].snapshot.Clone();
                return outSnapshot.ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Node;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
    }

    outPending = false;
    InspectNodeSnapshot snap = m_impl->ComputeNodeUnlocked(rootUri, path, m_impl->EffectiveReader(vrSnap));
    outSnapshot = snap.Clone();
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->nodeCache.size() >= Impl::kMaxCachedNodes) {
            m_impl->nodeCache.erase(0u);
        }
        Impl::CachedNode cn{};
        cn.key = keel::move(jobKey);
        cn.snapshot = keel::move(snap);
        m_impl->nodeCache.push_back(keel::move(cn));
    }
    return outSnapshot.ok;
}

bool FileInspectSource::QueryTensorTile(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format(
        "T|{}|{:X}|{}|{}|{}|{}",
        baseKey.as_ref(),
        slice.HashKey(),
        startRow,
        startCol,
        rowCount,
        colCount
    );

    keel::Arc<VirtualFileReader> vrSnap{};
    keel::u64 genSnap = 0u;
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->tileCache.size(); ++i) {
            if (m_impl->tileCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->tileCache[i].ok) {
                    CloneTensorTile(m_impl->tileCache[i].tile, outTile);
                }
                return m_impl->tileCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Tile;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.slice = slice.Clone();
            job.startRow = startRow;
            job.startCol = startCol;
            job.rowCount = rowCount;
            job.colCount = colCount;
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
        genSnap = m_impl->generation;
    }

    outPending = false;
    InspectTensorTile tile{};
    const bool ok = m_impl->ComputeTensorTileUnlocked(
        rootUri, path, slice, startRow, startCol, rowCount, colCount,
        m_impl->EffectiveReader(vrSnap), genSnap, tile
    );
    if (ok) {
        CloneTensorTile(tile, outTile);
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->tileCache.size() >= Impl::kMaxCachedTiles) {
            m_impl->tileCache.erase(0u);
        }
        Impl::CachedTile ct{};
        ct.key = keel::move(jobKey);
        ct.ok = ok;
        ct.tile = keel::move(tile);
        m_impl->tileCache.push_back(keel::move(ct));
    }
    return ok;
}

bool FileInspectSource::QueryTensorStats(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectSliceSpec& slice,
    InspectTensorStats& outStats,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("S|{}|{:X}", baseKey.as_ref(), slice.HashKey());

    keel::Arc<VirtualFileReader> vrSnap{};
    keel::u64 genSnap = 0u;
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->statsCache.size(); ++i) {
            if (m_impl->statsCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->statsCache[i].ok) {
                    outStats = m_impl->statsCache[i].stats;
                }
                return m_impl->statsCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Stats;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.slice = slice.Clone();
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
        genSnap = m_impl->generation;
    }

    outPending = false;
    const bool ok = m_impl->ComputeTensorStatsUnlocked(
        rootUri, path, slice, m_impl->EffectiveReader(vrSnap), genSnap, outStats
    );
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->statsCache.size() >= Impl::kMaxCachedNodes) {
            m_impl->statsCache.erase(0u);
        }
        Impl::CachedStats cs{};
        cs.key = keel::move(jobKey);
        cs.ok = ok;
        cs.stats = outStats;
        m_impl->statsCache.push_back(keel::move(cs));
    }
    return ok;
}

bool FileInspectSource::QuerySignalWindow(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 startFrame,
    keel::u32 frameCount,
    InspectSignalWindow& outWindow,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("W|{}|{}|{}", baseKey.as_ref(), startFrame, frameCount);

    keel::Arc<VirtualFileReader> vrSnap{};
    keel::u64 genSnap = 0u;
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->windowCache.size(); ++i) {
            if (m_impl->windowCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->windowCache[i].ok) {
                    const auto& src = m_impl->windowCache[i].window;
                    outWindow.startFrame = src.startFrame;
                    outWindow.frameCount = src.frameCount;
                    outWindow.channels = src.channels;
                    outWindow.planarSamples = src.planarSamples.clone();
                }
                return m_impl->windowCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Window;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.startFrame = startFrame;
            job.frameCount = frameCount;
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
        genSnap = m_impl->generation;
    }

    outPending = false;
    InspectSignalWindow win{};
    const bool ok = m_impl->ComputeSignalWindowUnlocked(
        rootUri, path, startFrame, frameCount, m_impl->EffectiveReader(vrSnap), genSnap, win
    );
    if (ok) {
        outWindow.startFrame = win.startFrame;
        outWindow.frameCount = win.frameCount;
        outWindow.channels = win.channels;
        outWindow.planarSamples = win.planarSamples.clone();
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->windowCache.size() >= Impl::kMaxCachedWindows) {
            m_impl->windowCache.erase(0u);
        }
        Impl::CachedWindow cw{};
        cw.key = keel::move(jobKey);
        cw.ok = ok;
        cw.window = keel::move(win);
        m_impl->windowCache.push_back(keel::move(cw));
    }
    return ok;
}

bool FileInspectSource::QueryImagePlane(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u32 pageIndex,
    InspectImagePlane& outPlane,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("P|{}|{}", baseKey.as_ref(), pageIndex);

    keel::Arc<VirtualFileReader> vrSnap{};
    keel::u64 genSnap = 0u;
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->planeCache.size(); ++i) {
            if (m_impl->planeCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->planeCache[i].ok) {
                    CloneImagePlane(m_impl->planeCache[i].plane, outPlane);
                }
                return m_impl->planeCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Plane;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.pageIndex = pageIndex;
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
        genSnap = m_impl->generation;
    }

    outPending = false;
    InspectImagePlane plane{};
    const bool ok = m_impl->ComputeImagePlaneUnlocked(
        rootUri, path, pageIndex, m_impl->EffectiveReader(vrSnap), genSnap, plane
    );
    if (ok) {
        CloneImagePlane(plane, outPlane);
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->planeCache.size() >= Impl::kMaxCachedPlanes) {
            m_impl->planeCache.erase(0u);
        }
        Impl::CachedPlane cp{};
        cp.key = keel::move(jobKey);
        cp.ok = ok;
        cp.plane = keel::move(plane);
        m_impl->planeCache.push_back(keel::move(cp));
    }
    return ok;
}

bool FileInspectSource::QueryFigureDocument(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::Array<guikit::plot::FigureDocument>& outFigures,
    bool& outPending
) {
    outFigures.clear();
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("F|{}", baseKey.as_ref());

    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->figureCache.size(); ++i) {
            if (m_impl->figureCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->figureCache[i].ok) {
                    CloneFiguresList(m_impl->figureCache[i].figures.as_ref(), outFigures);
                }
                return m_impl->figureCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Figure;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
    }

    outPending = false;
    keel::Array<guikit::plot::FigureDocument> figs{};
    const bool ok = m_impl->ComputeFiguresUnlocked(
        rootUri, path, m_impl->EffectiveReader(vrSnap), figs
    );
    if (ok) {
        CloneFiguresList(figs.as_ref(), outFigures);
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->figureCache.size() >= Impl::kMaxCachedFigures) {
            m_impl->figureCache.erase(0u);
        }
        Impl::CachedFigure cf{};
        cf.key = keel::move(jobKey);
        cf.ok = ok;
        cf.figures = keel::move(figs);
        m_impl->figureCache.push_back(keel::move(cf));
    }
    return ok;
}

bool FileInspectSource::QueryTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 windowOffset,
    keel::u32 maxBytes,
    InspectTextPayload& outText,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("TX|{}|{}|{}", baseKey.as_ref(), windowOffset, maxBytes);

    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->textCache.size(); ++i) {
            if (m_impl->textCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->textCache[i].ok) {
                    CloneTextPayload(m_impl->textCache[i].payload, outText);
                }
                return m_impl->textCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::Text;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.windowOffset = windowOffset;
            job.maxBytes = maxBytes;
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
    }

    outPending = false;
    InspectTextPayload txt{};
    const bool ok = m_impl->ComputeTextDataUnlocked(
        rootUri, path, windowOffset, maxBytes, m_impl->EffectiveReader(vrSnap), txt
    );
    if (ok) {
        CloneTextPayload(txt, outText);
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->textCache.size() >= Impl::kMaxCachedTexts) {
            m_impl->textCache.erase(0u);
        }
        Impl::CachedText ctx{};
        ctx.key = keel::move(jobKey);
        ctx.ok = ok;
        ctx.payload = keel::move(txt);
        m_impl->textCache.push_back(keel::move(ctx));
    }
    return ok;
}

bool FileInspectSource::CommitTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef utf8Text,
    keel::TextEncoding encoding,
    keel::EolKind eol,
    keel::String& outError
) {
    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        vrSnap = m_impl->virtualReaderArc;
    }

    keel::ArrayRef<InspectStep> subPath{};
    keel::String err{};
    const VirtualFileReader& vr = m_impl->EffectiveReader(vrSnap);
    keel::Arc<detail::LoadedTarget> t = m_impl->ResolveTargetUnlocked(rootUri, path, vr, subPath, err);
    if (!t || !t->ok) {
        outError = !err.empty() ? keel::move(err) : keel::String::from("Target not loaded");
        return false;
    }
    if (!subPath.empty()) {
        outError = keel::String::from("Cannot overwrite sub-node directly");
        return false;
    }
    {
        keel::LockGuard ioLock(t->ioMutex);
        if (!detail::CommitTargetTextData(*t, utf8Text, encoding, eol, vr, outError)) {
            return false;
        }
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        m_impl->ClearDerivedCachesLocked();
        ++m_impl->invalidationEpoch;
        ++m_impl->generation;
    }
    return true;
}

bool FileInspectSource::QueryByteWindow(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 offset,
    keel::u32 length,
    InspectByteWindow& outWindow,
    bool& outPending
) {
    const keel::String baseKey = FormatInspectPathKey(rootUri, path);
    keel::String jobKey = keel::format("BW|{}|{}|{}", baseKey.as_ref(), offset, length);

    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        for (keel::usize i = 0u; i < m_impl->byteCache.size(); ++i) {
            if (m_impl->byteCache[i].key == jobKey) {
                outPending = false;
                if (m_impl->byteCache[i].ok) {
                    CloneByteWindow(m_impl->byteCache[i].window, outWindow);
                }
                return m_impl->byteCache[i].ok;
            }
        }
        if (m_impl->asyncEnabled) {
            Impl::Job job{};
            job.kind = Impl::JobKind::ByteWindow;
            job.jobKey = keel::move(jobKey);
            job.rootUri = keel::String::from(rootUri);
            job.path = CloneInspectPath(path);
            job.windowOffset = offset;
            job.maxBytes = length;
            m_impl->EnqueueJobLocked(keel::move(job));
            outPending = true;
            return false;
        }
        vrSnap = m_impl->virtualReaderArc;
    }

    outPending = false;
    InspectByteWindow bw{};
    const bool ok = m_impl->ComputeByteWindowUnlocked(
        rootUri, path, offset, length, m_impl->EffectiveReader(vrSnap), bw
    );
    if (ok) {
        CloneByteWindow(bw, outWindow);
    }
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        if (m_impl->byteCache.size() >= Impl::kMaxCachedByteWindows) {
            m_impl->byteCache.erase(0u);
        }
        Impl::CachedByteWindow cbw{};
        cbw.key = keel::move(jobKey);
        cbw.ok = ok;
        cbw.window = keel::move(bw);
        m_impl->byteCache.push_back(keel::move(cbw));
    }
    return ok;
}

bool FileInspectSource::CanExtractToDisk(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    bool& outIsDirectory,
    keel::String& outSuggestedName
) {
    outIsDirectory = false;
    outSuggestedName.clear();

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    keel::Arc<detail::LoadedTarget> cur{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        cur = m_impl->FindCachedTargetLocked(rootUri);
    }
    if (!cur || !cur->ok || cur->kind != detail::DetectedFormat::Archive) {
        return false;
    }

    keel::ArrayRef<InspectStep> subPath = path;
    keel::usize depthGuard = 0u;
    while (cur && cur->ok && cur->kind == detail::DetectedFormat::Archive && !subPath.empty() && depthGuard < 8u) {
        keel::usize consumed = 0u;
        keel::usize entryIdx = 0u;
        keel::String entryPath{};
        {
            keel::LockGuard ioLock(cur->ioMutex);
            if (!detail::MatchArchiveFileEntryPrefix(*cur, subPath, consumed, entryIdx, entryPath)) {
                break;
            }
        }
        const keel::String childCacheKey = keel::format("{}::{}", cur->cacheKey.as_ref(), entryPath.as_ref());
        keel::Arc<detail::LoadedTarget> child{};
        {
            keel::LockGuard lock(m_impl->cacheMutex);
            child = m_impl->FindCachedTargetLocked(childCacheKey.as_ref());
        }
        if (!child) {
            // Entry inside archive not materialized as a target yet, or leaf file
            if (consumed == subPath.size()) {
                outIsDirectory = false;
                const keel::StringRef leaf = keel::path_basename(entryPath.as_ref());
                outSuggestedName = keel::String::from(leaf.empty() ? entryPath.as_ref() : leaf);
                return true;
            }
            return false;
        }
        cur = keel::move(child);
        subPath = subPath.slice(consumed, subPath.size() - consumed);
        ++depthGuard;
    }

    if (!cur || !cur->ok) {
        return false;
    }
    if (cur->kind == detail::DetectedFormat::Archive) {
        keel::LockGuard ioLock(cur->ioMutex);
        if (!detail::HasArchiveDirectoryPrefix(*cur, subPath)) {
            return false;
        }
        outIsDirectory = true;
        if (!subPath.empty() && !subPath.back().name.empty()) {
            outSuggestedName = subPath.back().name.clone();
        } else {
            const keel::StringRef stem = keel::path_stem(cur->displayName.as_ref());
            outSuggestedName = keel::String::from(stem.empty() ? cur->displayName.as_ref() : stem);
        }
        return true;
    }
    if (!cur->isDiskFile && subPath.empty()) {
        outIsDirectory = false;
        outSuggestedName = cur->displayName.clone();
        return true;
    }
#else
    keel::discard(rootUri);
    keel::discard(path);
#endif
    return false;
}

bool FileInspectSource::ExtractToDisk(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef destDiskPath,
    keel::String& outError
) {
    outError.clear();
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    if (destDiskPath.empty()) {
        outError = keel::String::from("Destination path is empty");
        return false;
    }
    keel::Arc<VirtualFileReader> vrSnap{};
    {
        keel::LockGuard lock(m_impl->cacheMutex);
        vrSnap = m_impl->virtualReaderArc;
    }
    keel::ArrayRef<InspectStep> subPath{};
    keel::Arc<detail::LoadedTarget> t = m_impl->ResolveTargetUnlocked(
        rootUri, path, m_impl->EffectiveReader(vrSnap), subPath, outError
    );
    if (!t || !t->ok) {
        if (outError.empty()) outError = keel::String::from("Cannot open archive target");
        return false;
    }

    keel::LockGuard ioLock(t->ioMutex);
    if (t->kind == detail::DetectedFormat::Archive) {
        return detail::ExtractArchiveSubtreeToDir(*t, subPath, destDiskPath, outError);
    }
    if (!t->isDiskFile && t->hasFullBytesInMemory) {
        const keel::StringRef parentDir = keel::path_dirname(destDiskPath);
        if (!parentDir.empty()) {
            if (const keel::Error mkErr = keel::fs_create_dirs(parentDir); mkErr.is_err()) {
                outError = keel::format("Cannot create parent folder '{}'", parentDir);
                return false;
            }
        }
        if (const keel::Error wErr = keel::fs_write_file_atomic(destDiskPath, t->inMemoryBytes.as_ref()); wErr.is_err()) {
            outError = keel::format("Failed to write '{}'", destDiskPath);
            return false;
        }
        return true;
    }
    outError = keel::String::from("Target is already a host disk file");
    return false;
#else
    keel::discard(rootUri);
    keel::discard(path);
    keel::discard(destDiskPath);
    outError = keel::String::from("Archive extraction support is not compiled in");
    return false;
#endif
}

} // namespace guikit::inspector
