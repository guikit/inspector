#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/formats/format_common.hpp"

#include "keel/atomic.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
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

    // MATLAB .fig vs .mat check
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
    // Check compound .tar.gz / .tar.lz4 / .tar.xz or magic-detected compressed tar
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

// ============================================================================
// FileInspectSource Implementation
// ============================================================================

struct FileInspectSource::Impl {
    static constexpr keel::usize kMaxCachedTargets = 16u;
    static constexpr keel::usize kMaxCachedNodes = 64u;
    static constexpr keel::usize kMaxCachedTiles = 48u;
    static constexpr keel::usize kMaxCachedWindows = 12u;
    static constexpr keel::usize kMaxCachedPlanes = 16u;

    struct CachedNode {
        keel::String key{};
        InspectNodeSnapshot snapshot{};
    };

    struct CachedTile {
        keel::String key{};
        InspectTensorTile tile{};
    };

    struct CachedStats {
        keel::String key{};
        InspectTensorStats stats{};
    };

    struct CachedWindow {
        keel::String key{};
        InspectSignalWindow window{};
    };

    struct CachedPlane {
        keel::String key{};
        InspectImagePlane plane{};
    };

    enum class JobKind : keel::u8 {
        Node = 0u,
        Tile,
        Stats,
        Window,
        Plane,
        Figure,
        Text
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

    mutable keel::Mutex mutex{};
    keel::CondVar cv{};
    keel::Thread worker{};
    bool asyncEnabled = false;
    bool stopWorker = false;
    VirtualFileReader virtualReader{};
    keel::Function<void()> wakeCallback{};

    keel::Atomic<keel::u32> dirtyFlag{0u};
    keel::u64 generation = 1u;

    keel::Array<keel::UniquePtr<detail::LoadedTarget>> targets{};
    keel::Array<CachedNode> nodeCache{};
    keel::Array<CachedTile> tileCache{};
    keel::Array<CachedStats> statsCache{};
    keel::Array<CachedWindow> windowCache{};
    keel::Array<CachedPlane> planeCache{};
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

    void StartWorker() {
        keel::LockGuard lock(mutex);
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
            keel::LockGuard lock(mutex);
            stopWorker = true;
            jobQueue.clear();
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
            {
                keel::UniqueLock<keel::Mutex> ulock(mutex);
                cv.wait(ulock, [this]() noexcept { return stopWorker || !jobQueue.empty(); });
                if (stopWorker) {
                    return;
                }
                job = keel::move(jobQueue[0]);
                jobQueue.erase(0u);
            }

            keel::Function<void()> wakeCopy{};
            {
                keel::LockGuard lock(mutex);
                ExecuteJobLocked(job);
                for (keel::usize i = 0u; i < inFlightKeys.size(); ++i) {
                    if (inFlightKeys[i] == job.jobKey) {
                        inFlightKeys.erase(i);
                        break;
                    }
                }
                if (wakeCallback) {
                    // Trigger UI event loop wake-up outside or at end of job
                    dirtyFlag.store(1u);
                    wakeCallback();
                    continue;
                }
            }
            dirtyFlag.store(1u);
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

    void OpenTargetPayloadLocked(detail::LoadedTarget& t) {
        keel::Array<keel::u8> magicBuf{};
        keel::ByteRef magicRef{};

        if (t.hasFullBytesInMemory) {
            t.totalByteSize = keel::as<keel::u64>(t.inMemoryBytes.size());
            const keel::usize n = t.inMemoryBytes.size() < 4096u ? t.inMemoryBytes.size() : 4096u;
            magicRef = keel::ByteRef(t.inMemoryBytes.data(), n);
        } else if (virtualReader) {
            auto bytesRes = virtualReader(t.diskPath.as_ref());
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
        // Auto-promote `.mat` files containing `hgS_*` / `hgM_*` Handle Graphics trees to `DetectedFormat::Fig`
        // AND gracefully fall back `.fig` files without HG roots to `Mat`!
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
                opened = detail::OpenFigTarget(t, virtualReader);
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
                opened = detail::OpenJsonTarget(t, virtualReader);
                break;
            case detail::DetectedFormat::Xml:
                opened = detail::OpenXmlTarget(t, virtualReader);
                break;
            case detail::DetectedFormat::Csv:
                opened = detail::OpenCsvTarget(t, virtualReader);
                break;
            case detail::DetectedFormat::Xls:
                opened = detail::OpenXlsTarget(t, virtualReader);
                break;
            case detail::DetectedFormat::Audio:
                opened = detail::OpenAudioTarget(t);
                break;
            case detail::DetectedFormat::Image:
                opened = detail::OpenImageTarget(t);
                break;
            case detail::DetectedFormat::Dicom:
                opened = detail::OpenDicomTarget(t, virtualReader);
                break;
            case detail::DetectedFormat::Markdown:
                opened = detail::OpenTextOrMarkdownTarget(t, true, virtualReader);
                break;
            case detail::DetectedFormat::Text:
                opened = detail::OpenTextOrMarkdownTarget(t, false, virtualReader);
                break;
            case detail::DetectedFormat::Binary:
                opened = detail::OpenBinaryTarget(t);
                break;
        }

        // Universal fallback: even if a corrupt structured header fails to parse, if the file itself exists
        // and has bytes, only report error on non-existent files; corrupt containers still expose their errorMsg
        // or fallback cleanly when explicitly requested.
        keel::discard(opened);
    }

    detail::LoadedTarget* FindCachedTargetLocked(keel::StringRef cacheKey) noexcept {
        for (keel::usize i = 0u; i < targets.size(); ++i) {
            if (targets[i]->cacheKey.as_ref() == cacheKey) {
                return targets[i].get();
            }
        }
        return nullptr;
    }

    detail::LoadedTarget& EnsureRootTargetLocked(keel::StringRef rootUri) {
        if (auto* existing = FindCachedTargetLocked(rootUri)) {
            return *existing;
        }
        if (targets.size() >= kMaxCachedTargets) {
            targets.erase(0u);
        }
        auto t = keel::make_unique<detail::LoadedTarget>();
        t->cacheKey = keel::String::from(rootUri);
        t->diskPath = keel::String::from(rootUri);
        const keel::StringRef base = keel::path_basename(rootUri);
        t->displayName = keel::String::from(base.empty() ? rootUri : base);
        t->isDiskFile = true;
        OpenTargetPayloadLocked(*t);
        targets.push_back(keel::move(t));
        return *targets.back();
    }

    /// Resolves `(rootUri, path)` across zero or more nested `.zip` / `.tar*` / `.7z` archives!
    /// Returns the innermost `LoadedTarget` and sets `outSubPath` to the remaining in-target steps.
    detail::LoadedTarget* ResolveTargetLocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::ArrayRef<InspectStep>& outSubPath,
        keel::String& outError
    ) {
        outError.clear();
        detail::LoadedTarget* cur = &EnsureRootTargetLocked(rootUri);
        outSubPath = path;
        if (!cur->ok) {
            outError = cur->errorMsg.clone();
            return cur;
        }

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
        keel::usize depthGuard = 0u;
        while (cur->kind == detail::DetectedFormat::Archive && !outSubPath.empty() && depthGuard < 8u) {
            keel::usize consumed = 0u;
            keel::usize entryIdx = 0u;
            keel::String entryPath{};
            if (!detail::MatchArchiveFileEntryPrefix(*cur, outSubPath, consumed, entryIdx, entryPath)) {
                break; // `outSubPath` refers to a folder inside `cur` archive!
            }

            const keel::String childCacheKey = keel::format("{}::{}", cur->cacheKey.as_ref(), entryPath.as_ref());
            detail::LoadedTarget* child = FindCachedTargetLocked(childCacheKey.as_ref());
            if (!child) {
                auto extRes = cur->archiveReader.extract(entryIdx);
                if (!extRes) {
                    outError = keel::format("Failed to extract archive entry '{}'", entryPath.as_ref());
                    return nullptr;
                }
                if (targets.size() >= kMaxCachedTargets) {
                    // Protect `cur` from eviction!
                    if (targets[0].get() == cur && targets.size() > 1u) {
                        targets.erase(1u);
                    } else {
                        targets.erase(0u);
                    }
                }
                auto nt = keel::make_unique<detail::LoadedTarget>();
                nt->cacheKey = childCacheKey.clone();
                const keel::StringRef base = keel::path_basename(entryPath.as_ref());
                nt->displayName = keel::String::from(base.empty() ? entryPath.as_ref() : base);
                nt->isDiskFile = false;
                nt->inMemoryBytes = keel::move(extRes.value());
                nt->hasFullBytesInMemory = true;
                nt->totalByteSize = keel::as<keel::u64>(nt->inMemoryBytes.size());
                OpenTargetPayloadLocked(*nt);
                targets.push_back(keel::move(nt));
                child = targets.back().get();
            }

            cur = child;
            outSubPath = outSubPath.slice(consumed, outSubPath.size() - consumed);
            if (!cur->ok) {
                outError = cur->errorMsg.clone();
                return cur;
            }
            ++depthGuard;
        }
#endif
        return cur;
    }

    // ------------------------------------------------------------------------
    // Synchronous Compute Operations (executed under `mutex`)
    // ------------------------------------------------------------------------

    InspectNodeSnapshot ComputeNodeLocked(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        detail::LoadedTarget* t = ResolveTargetLocked(rootUri, path, subPath, err);
        if (!t || !t->ok) {
            InspectNodeSnapshot snap{};
            snap.ok = false;
            snap.errorMsg = !err.empty() ? keel::move(err) : keel::String::from("Failed to open target");
            return snap;
        }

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
                    snap.text.writable = t->isDiskFile && !virtualReader;
                    snap.text.totalBytes = t->totalByteSize;
                    snap.text.lineCount = t->textLineCount;
                    snap.text.languageHint = t->displayName.clone();
                }
            }
            return snap;
        }

        switch (t->kind) {
            case detail::DetectedFormat::Archive:
                return detail::ComputeArchiveNode(*t, subPath);
            case detail::DetectedFormat::Fig:
                return detail::ComputeFigNode(*t, subPath);
            case detail::DetectedFormat::Mat:
                return detail::ComputeMatNode(*t, subPath);
            case detail::DetectedFormat::Hdf5:
                return detail::ComputeHdf5Node(*t, subPath);
            case detail::DetectedFormat::Json:
                return detail::ComputeJsonNode(*t, subPath);
            case detail::DetectedFormat::Xml:
                return detail::ComputeXmlNode(*t, subPath);
            case detail::DetectedFormat::Audio:
                return detail::ComputeAudioNode(*t);
            case detail::DetectedFormat::Image:
                return detail::ComputeImageNode(*t);
            case detail::DetectedFormat::Dicom:
                return detail::ComputeDicomNode(*t);
            case detail::DetectedFormat::Markdown:
                return detail::ComputeTextOrMarkdownNode(*t, true);
            case detail::DetectedFormat::Text:
                return detail::ComputeTextOrMarkdownNode(*t, false);
            case detail::DetectedFormat::Binary:
            case detail::DetectedFormat::Csv:
            case detail::DetectedFormat::Xls:
                return detail::ComputeBinaryNode(*t);
        }
        return detail::ComputeBinaryNode(*t);
    }

    bool ComputeTensorTileLocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        InspectTensorTile& outTile
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        detail::LoadedTarget* t = ResolveTargetLocked(rootUri, path, subPath, err);
        if (!t || !t->ok) return false;

        if (t->usesMemStore) {
            bool dummy = false;
            return t->memStore.QueryTensorTile(
                t->cacheKey.as_ref(), subPath, slice, startRow, startCol, rowCount, colCount, outTile, dummy
            );
        }

        switch (t->kind) {
            case detail::DetectedFormat::Fig:
            case detail::DetectedFormat::Mat:
                return detail::ComputeMatTensorTile(*t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Hdf5:
                return detail::ComputeHdf5TensorTile(*t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Json:
                return detail::ComputeJsonTensorTile(*t, subPath, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Audio:
                return detail::ComputeAudioTensorTile(*t, slice, startRow, startCol, rowCount, colCount, outTile);
            case detail::DetectedFormat::Image:
            case detail::DetectedFormat::Dicom: {
                const keel::u32 page = slice.fixedIndices.size() >= 4u
                    ? keel::as<keel::u32>(slice.fixedIndices[3])
                    : (slice.fixedIndices.size() >= 3u && t->kind == detail::DetectedFormat::Dicom
                           ? keel::as<keel::u32>(slice.fixedIndices[2])
                           : 0u);
                InspectImagePlane plane{};
                if (!ComputeImagePlaneLocked(rootUri, path, page, plane)) return false;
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

    bool ComputeTensorStatsLocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        InspectTensorStats& outStats
    ) {
        outStats = InspectTensorStats{};
        InspectTensorTile tile{};
        if (!ComputeTensorTileLocked(rootUri, path, slice, 0u, 0u, 1024u, 256u, tile)) {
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

    bool ComputeSignalWindowLocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 startFrame,
        keel::u32 frameCount,
        InspectSignalWindow& outWindow
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        detail::LoadedTarget* t = ResolveTargetLocked(rootUri, path, subPath, err);
        if (!t || !t->ok) return false;

        if (t->usesMemStore) {
            bool dummy = false;
            return t->memStore.QuerySignalWindow(t->cacheKey.as_ref(), subPath, startFrame, frameCount, outWindow, dummy);
        }

        if (t->kind == detail::DetectedFormat::Audio) {
            return detail::ComputeAudioSignalWindow(*t, startFrame, frameCount, outWindow);
        }

        const InspectNodeSnapshot snap = ComputeNodeLocked(rootUri, path);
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
        if (!ComputeTensorTileLocked(rootUri, path, sl, startFrame, 0u, cnt, chs, tile)) {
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

    bool ComputeImagePlaneLocked(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u32 pageIndex,
        InspectImagePlane& outPlane
    ) {
        keel::ArrayRef<InspectStep> subPath{};
        keel::String err{};
        detail::LoadedTarget* t = ResolveTargetLocked(rootUri, path, subPath, err);
        if (!t || !t->ok) return false;

        if (t->usesMemStore) {
            bool dummy = false;
            return t->memStore.QueryImagePlane(t->cacheKey.as_ref(), subPath, pageIndex, outPlane, dummy);
        }

        if (t->kind == detail::DetectedFormat::Image) {
            return detail::ComputeRasterImagePlane(*t, pageIndex, generation, outPlane);
        }
        if (t->kind == detail::DetectedFormat::Dicom) {
            return detail::ComputeDicomImagePlane(*t, pageIndex, generation, outPlane);
        }

        if (t->kind == detail::DetectedFormat::Mat ||
            t->kind == detail::DetectedFormat::Fig ||
            t->kind == detail::DetectedFormat::Hdf5) {
            const InspectNodeSnapshot snap = ComputeNodeLocked(rootUri, path);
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
            outPlane.generation = (generation << 16u) ^ 1u;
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
                if (!ComputeTensorTileLocked(rootUri, path, sl, 0u, 0u, h, w, tile)) {
                    return false;
                }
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

    void ClearDerivedCachesLocked() noexcept {
        nodeCache.clear();
        tileCache.clear();
        statsCache.clear();
        windowCache.clear();
        planeCache.clear();
    }

    void ExecuteJobLocked(const Job& job) {
        switch (job.kind) {
            case JobKind::Node: {
                InspectNodeSnapshot snap = ComputeNodeLocked(job.rootUri.as_ref(), job.path.as_ref());
                if (nodeCache.size() >= kMaxCachedNodes) {
                    nodeCache.erase(0u);
                }
                CachedNode cn{};
                cn.key = job.jobKey.clone();
                cn.snapshot = keel::move(snap);
                nodeCache.push_back(keel::move(cn));
                break;
            }
            case JobKind::Tile: {
                InspectTensorTile tile{};
                if (ComputeTensorTileLocked(
                        job.rootUri.as_ref(),
                        job.path.as_ref(),
                        job.slice,
                        job.startRow,
                        job.startCol,
                        job.rowCount,
                        job.colCount,
                        tile
                    )) {
                    if (tileCache.size() >= kMaxCachedTiles) {
                        tileCache.erase(0u);
                    }
                    CachedTile ct{};
                    ct.key = job.jobKey.clone();
                    ct.tile = keel::move(tile);
                    tileCache.push_back(keel::move(ct));
                }
                break;
            }
            case JobKind::Stats: {
                InspectTensorStats st{};
                if (ComputeTensorStatsLocked(job.rootUri.as_ref(), job.path.as_ref(), job.slice, st)) {
                    if (statsCache.size() >= kMaxCachedNodes) {
                        statsCache.erase(0u);
                    }
                    CachedStats cs{};
                    cs.key = job.jobKey.clone();
                    cs.stats = st;
                    statsCache.push_back(keel::move(cs));
                }
                break;
            }
            case JobKind::Window: {
                InspectSignalWindow win{};
                if (ComputeSignalWindowLocked(
                        job.rootUri.as_ref(),
                        job.path.as_ref(),
                        job.startFrame,
                        job.frameCount,
                        win
                    )) {
                    if (windowCache.size() >= kMaxCachedWindows) {
                        windowCache.erase(0u);
                    }
                    CachedWindow cw{};
                    cw.key = job.jobKey.clone();
                    cw.window = keel::move(win);
                    windowCache.push_back(keel::move(cw));
                }
                break;
            }
            case JobKind::Plane: {
                InspectImagePlane plane{};
                if (ComputeImagePlaneLocked(job.rootUri.as_ref(), job.path.as_ref(), job.pageIndex, plane)) {
                    if (planeCache.size() >= kMaxCachedPlanes) {
                        planeCache.erase(0u);
                    }
                    CachedPlane cp{};
                    cp.key = job.jobKey.clone();
                    cp.plane = keel::move(plane);
                    planeCache.push_back(keel::move(cp));
                }
                break;
            }
            case JobKind::Figure:
            case JobKind::Text: {
                keel::ArrayRef<InspectStep> subPath{};
                keel::String err{};
                detail::LoadedTarget* t = ResolveTargetLocked(job.rootUri.as_ref(), job.path.as_ref(), subPath, err);
                if (t && t->ok && job.kind == JobKind::Text) {
                    InspectTextPayload tmp{};
                    keel::discard(detail::QueryTargetTextData(*t, virtualReader, job.windowOffset, job.maxBytes, tmp));
                }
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
    keel::LockGuard lock(m_impl->mutex);
    m_impl->virtualReader = keel::move(reader);
}

void FileInspectSource::SetWakeCallback(keel::Function<void()> onWake) {
    keel::LockGuard lock(m_impl->mutex);
    m_impl->wakeCallback = keel::move(onWake);
}

void FileInspectSource::SetAsyncEnabled(bool enabled) {
    if (enabled) {
        m_impl->StartWorker();
    } else {
        m_impl->StopWorker();
    }
}

bool FileInspectSource::IsAsyncEnabled() const noexcept {
    keel::LockGuard lock(m_impl->mutex);
    return m_impl->asyncEnabled;
}

void FileInspectSource::InvalidateAll() {
    keel::LockGuard lock(m_impl->mutex);
    m_impl->targets.clear();
    m_impl->ClearDerivedCachesLocked();
    ++m_impl->generation;
}

void FileInspectSource::InvalidateFile(keel::StringRef path) {
    keel::LockGuard lock(m_impl->mutex);
    keel::String archivePrefix = keel::format("{}::", path);
    for (keel::usize i = m_impl->targets.size(); i > 0u; --i) {
        const keel::StringRef k = m_impl->targets[i - 1u]->cacheKey.as_ref();
        if (k == path || k.starts_with(archivePrefix.as_ref())) {
            m_impl->targets.erase(i - 1u);
        }
    }
    m_impl->ClearDerivedCachesLocked();
    ++m_impl->generation;
}

bool FileInspectSource::Pump() noexcept {
    if (m_impl->dirtyFlag.exchange(0u) != 0u) {
        keel::LockGuard lock(m_impl->mutex);
        ++m_impl->generation;
        return true;
    }
    return false;
}

keel::u64 FileInspectSource::Generation() const noexcept {
    keel::LockGuard lock(m_impl->mutex);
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

    keel::LockGuard lock(m_impl->mutex);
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
    outPending = false;
    InspectNodeSnapshot snap = m_impl->ComputeNodeLocked(rootUri, path);
    outSnapshot = snap.Clone();
    if (m_impl->nodeCache.size() >= Impl::kMaxCachedNodes) {
        m_impl->nodeCache.erase(0u);
    }
    Impl::CachedNode cn{};
    cn.key = keel::move(jobKey);
    cn.snapshot = keel::move(snap);
    m_impl->nodeCache.push_back(keel::move(cn));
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

    auto cloneTile = [](const InspectTensorTile& src, InspectTensorTile& dst) {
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
    };

    keel::LockGuard lock(m_impl->mutex);
    for (keel::usize i = 0u; i < m_impl->tileCache.size(); ++i) {
        if (m_impl->tileCache[i].key == jobKey) {
            outPending = false;
            cloneTile(m_impl->tileCache[i].tile, outTile);
            return true;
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
    outPending = false;
    InspectTensorTile tile{};
    if (!m_impl->ComputeTensorTileLocked(rootUri, path, slice, startRow, startCol, rowCount, colCount, tile)) {
        return false;
    }
    cloneTile(tile, outTile);
    if (m_impl->tileCache.size() >= Impl::kMaxCachedTiles) {
        m_impl->tileCache.erase(0u);
    }
    Impl::CachedTile ct{};
    ct.key = keel::move(jobKey);
    ct.tile = keel::move(tile);
    m_impl->tileCache.push_back(keel::move(ct));
    return true;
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

    keel::LockGuard lock(m_impl->mutex);
    for (keel::usize i = 0u; i < m_impl->statsCache.size(); ++i) {
        if (m_impl->statsCache[i].key == jobKey) {
            outPending = false;
            outStats = m_impl->statsCache[i].stats;
            return true;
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
    outPending = false;
    if (!m_impl->ComputeTensorStatsLocked(rootUri, path, slice, outStats)) {
        return false;
    }
    if (m_impl->statsCache.size() >= Impl::kMaxCachedNodes) {
        m_impl->statsCache.erase(0u);
    }
    Impl::CachedStats cs{};
    cs.key = keel::move(jobKey);
    cs.stats = outStats;
    m_impl->statsCache.push_back(keel::move(cs));
    return true;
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

    keel::LockGuard lock(m_impl->mutex);
    for (keel::usize i = 0u; i < m_impl->windowCache.size(); ++i) {
        if (m_impl->windowCache[i].key == jobKey) {
            outPending = false;
            const auto& src = m_impl->windowCache[i].window;
            outWindow.startFrame = src.startFrame;
            outWindow.frameCount = src.frameCount;
            outWindow.channels = src.channels;
            outWindow.planarSamples = src.planarSamples.clone();
            return true;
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
    outPending = false;
    InspectSignalWindow win{};
    if (!m_impl->ComputeSignalWindowLocked(rootUri, path, startFrame, frameCount, win)) {
        return false;
    }
    outWindow.startFrame = win.startFrame;
    outWindow.frameCount = win.frameCount;
    outWindow.channels = win.channels;
    outWindow.planarSamples = win.planarSamples.clone();
    if (m_impl->windowCache.size() >= Impl::kMaxCachedWindows) {
        m_impl->windowCache.erase(0u);
    }
    Impl::CachedWindow cw{};
    cw.key = keel::move(jobKey);
    cw.window = keel::move(win);
    m_impl->windowCache.push_back(keel::move(cw));
    return true;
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

    auto clonePlane = [](const InspectImagePlane& src, InspectImagePlane& dst) {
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
    };

    keel::LockGuard lock(m_impl->mutex);
    for (keel::usize i = 0u; i < m_impl->planeCache.size(); ++i) {
        if (m_impl->planeCache[i].key == jobKey) {
            outPending = false;
            clonePlane(m_impl->planeCache[i].plane, outPlane);
            return true;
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
    outPending = false;
    InspectImagePlane plane{};
    if (!m_impl->ComputeImagePlaneLocked(rootUri, path, pageIndex, plane)) {
        return false;
    }
    clonePlane(plane, outPlane);
    if (m_impl->planeCache.size() >= Impl::kMaxCachedPlanes) {
        m_impl->planeCache.erase(0u);
    }
    Impl::CachedPlane cp{};
    cp.key = keel::move(jobKey);
    cp.plane = keel::move(plane);
    m_impl->planeCache.push_back(keel::move(cp));
    return true;
}

bool FileInspectSource::QueryFigureDocument(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::Array<guikit::plot::FigureDocument>& outFigures,
    bool& outPending
) {
    outPending = false;
    keel::LockGuard lock(m_impl->mutex);

    if (m_impl->asyncEnabled && !m_impl->FindCachedTargetLocked(rootUri)) {
        const keel::String baseKey = FormatInspectPathKey(rootUri, path);
        Impl::Job job{};
        job.kind = Impl::JobKind::Figure;
        job.jobKey = keel::format("F|{}", baseKey.as_ref());
        job.rootUri = keel::String::from(rootUri);
        job.path = CloneInspectPath(path);
        m_impl->EnqueueJobLocked(keel::move(job));
        outPending = true;
        return false;
    }

    keel::ArrayRef<InspectStep> subPath{};
    keel::String err{};
    detail::LoadedTarget* t = m_impl->ResolveTargetLocked(rootUri, path, subPath, err);
    if (!t || !t->ok) {
        return false;
    }
    return detail::QueryTargetFigures(*t, outFigures);
}

bool FileInspectSource::QueryTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 windowOffset,
    keel::u32 maxBytes,
    InspectTextPayload& outText,
    bool& outPending
) {
    outPending = false;
    keel::LockGuard lock(m_impl->mutex);

    if (m_impl->asyncEnabled && !m_impl->FindCachedTargetLocked(rootUri)) {
        const keel::String baseKey = FormatInspectPathKey(rootUri, path);
        Impl::Job job{};
        job.kind = Impl::JobKind::Text;
        job.jobKey = keel::format("TX|{}|{}", baseKey.as_ref(), windowOffset);
        job.rootUri = keel::String::from(rootUri);
        job.path = CloneInspectPath(path);
        job.windowOffset = windowOffset;
        job.maxBytes = maxBytes;
        m_impl->EnqueueJobLocked(keel::move(job));
        outPending = true;
        return false;
    }

    keel::ArrayRef<InspectStep> subPath{};
    keel::String err{};
    detail::LoadedTarget* t = m_impl->ResolveTargetLocked(rootUri, path, subPath, err);
    if (!t || !t->ok || !subPath.empty()) {
        return false;
    }
    return detail::QueryTargetTextData(*t, m_impl->virtualReader, windowOffset, maxBytes, outText);
}

bool FileInspectSource::CommitTextData(
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::StringRef utf8Text,
    keel::TextEncoding encoding,
    keel::EolKind eol,
    keel::String& outError
) {
    keel::LockGuard lock(m_impl->mutex);
    keel::ArrayRef<InspectStep> subPath{};
    keel::String err{};
    detail::LoadedTarget* t = m_impl->ResolveTargetLocked(rootUri, path, subPath, err);
    if (!t || !t->ok) {
        outError = !err.empty() ? keel::move(err) : keel::String::from("Target not loaded");
        return false;
    }
    if (!subPath.empty()) {
        outError = keel::String::from("Cannot overwrite sub-node directly");
        return false;
    }
    if (!detail::CommitTargetTextData(*t, utf8Text, encoding, eol, m_impl->virtualReader, outError)) {
        return false;
    }
    m_impl->ClearDerivedCachesLocked();
    ++m_impl->generation;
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
    outPending = false;
    keel::LockGuard lock(m_impl->mutex);
    keel::ArrayRef<InspectStep> subPath{};
    keel::String err{};
    detail::LoadedTarget* t = m_impl->ResolveTargetLocked(rootUri, path, subPath, err);
    if (!t || !t->ok) {
        return false;
    }
    return detail::QueryTargetByteWindow(*t, m_impl->virtualReader, offset, length, outWindow);
}

} // namespace guikit::inspector
