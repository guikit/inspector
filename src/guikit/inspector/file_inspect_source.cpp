#include "guikit/inspector/inspect_source.hpp"

#include "keel/atomic.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/number.h"
#include "keel/sync.h"
#include "keel/thread.h"

#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
#include "keel/imagefile.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
#include "keel/matfile.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
#include "keel/hdf5/file.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
#include "keel/audiofile.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
#include "keel/dicom.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_CSV)
#include "keel/csv.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_XLS)
#include "keel/xls.h"
#endif

namespace guikit::inspector {

namespace {

enum class DetectedFileKind : keel::u8 {
    Unknown = 0u,
    Mat,
    Hdf5,
    Audio,
    Image,
    Dicom,
    Csv,
    Xls
};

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

DetectedFileKind DetectByMagicAndExt(keel::StringRef path, keel::ByteRef magic) noexcept {
    const keel::String ext = LowerExtension(path);

    if (!magic.empty()) {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
        if (ext == "dcm" || ext == "dicom" || magic.size() >= 132u) {
            if (keel::dicom::is_dicom_bytes(magic)) {
                return DetectedFileKind::Dicom;
            }
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
        // MAT v7.3 has a 512-byte MAT header followed by HDF5 signature; detect_version handles v4/v6/v7/v7.3.
        if (ext == "mat") {
            if (keel::matfile::detect_version(magic).has_value()) {
                return DetectedFileKind::Mat;
            }
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
        if (keel::hdf5::File::is_hdf5(magic)) {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
            if (ext == "mat" && keel::matfile::detect_version(magic).has_value()) {
                return DetectedFileKind::Mat;
            }
#endif
            return DetectedFileKind::Hdf5;
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
        if (auto mv = keel::matfile::detect_version(magic); mv.has_value()) {
            // Mat v4 detection on arbitrary short headers can be loose; require .mat extension for v4
            if (mv.value() != keel::matfile::MatVersion::V4 || ext == "mat") {
                return DetectedFileKind::Mat;
            }
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
        if (keel::audiofile::sniff_audio_format(magic) != keel::audiofile::AudioFormat::Unknown) {
            return DetectedFileKind::Audio;
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
        if (keel::imagefile::sniff_image_format(magic) != keel::imagefile::ImageFormat::Unknown) {
            return DetectedFileKind::Image;
        }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_XLS)
        if (ext == "xls" || ext == "xlsx") {
            if (keel::xls::detect_format(magic) != keel::xls::Format::Unknown) {
                return DetectedFileKind::Xls;
            }
        }
#endif
    }

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (ext == "mat") {
        return DetectedFileKind::Mat;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    if (ext == "h5" || ext == "hdf5" || ext == "he5" || ext == "nde" || ext == "nc") {
        return DetectedFileKind::Hdf5;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
    if (ext == "wav" || ext == "flac" || ext == "mp3" || ext == "aiff" || ext == "aif" ||
        ext == "au" || ext == "caf" || ext == "w64" || ext == "rf64" || ext == "bw64") {
        return DetectedFileKind::Audio;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" ||
        ext == "tif" || ext == "tiff" || ext == "bmp" || ext == "tga" ||
        ext == "pnm" || ext == "pgm" || ext == "ppm" || ext == "pbm" || ext == "gif") {
        return DetectedFileKind::Image;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    if (ext == "dcm" || ext == "dicom" || ext == "ima") {
        return DetectedFileKind::Dicom;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_CSV)
    if (ext == "csv" || ext == "tsv") {
        return DetectedFileKind::Csv;
    }
#endif
#if defined(GUIKIT_INSPECTOR_HAS_XLS)
    if (ext == "xls" || ext == "xlsx") {
        return DetectedFileKind::Xls;
    }
#endif
    return DetectedFileKind::Unknown;
}

void PushAttr(
    keel::Array<InspectAttribute>& attrs,
    keel::StringRef key,
    keel::StringRef value,
    keel::StringRef vr = {},
    keel::StringRef tag = {}
) {
    InspectAttribute a{};
    a.key = keel::String::from(key);
    a.valueText = keel::String::from(value);
    if (!vr.empty()) {
        a.vrText = keel::String::from(vr);
    }
    if (!tag.empty()) {
        a.tagText = keel::String::from(tag);
    }
    attrs.push_back(keel::move(a));
}

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)

InspectDType MapMatClass(keel::matfile::MatClass cls, bool isComplex) noexcept {
    if (isComplex && keel::matfile::class_is_numeric(cls)) {
        return InspectDType::Complex64;
    }
    using MC = keel::matfile::MatClass;
    switch (cls) {
        case MC::Double:  return InspectDType::Float64;
        case MC::Single:  return InspectDType::Float32;
        case MC::Int8:    return InspectDType::Int8;
        case MC::Uint8:   return InspectDType::UInt8;
        case MC::Int16:   return InspectDType::Int16;
        case MC::Uint16:  return InspectDType::UInt16;
        case MC::Int32:   return InspectDType::Int32;
        case MC::Uint32:  return InspectDType::UInt32;
        case MC::Int64:   return InspectDType::Int64;
        case MC::Uint64:  return InspectDType::UInt64;
        case MC::Logical: return InspectDType::Logical;
        case MC::Char:    return InspectDType::Char;
        case MC::Cell:    return InspectDType::Cell;
        case MC::Struct:  return InspectDType::Struct;
        case MC::Object:  return InspectDType::Object;
        case MC::Sparse:  return InspectDType::Float64;
    }
    return InspectDType::Opaque;
}

keel::String FormatMatDims(keel::ArrayRef<keel::usize> dims) {
    keel::Array<keel::u64> u64Dims{};
    u64Dims.reserve(dims.size());
    for (keel::usize i = 0u; i < dims.size(); ++i) {
        u64Dims.push_back(keel::as<keel::u64>(dims[i]));
    }
    return FormatDimensionsText(u64Dims.as_ref());
}

keel::f64 ReadMatNumericAt(const keel::matfile::MatArray& arr, keel::usize idx, bool imagPart) noexcept {
    using MC = keel::matfile::MatClass;
    if (imagPart) {
        if (!arr.is_complex || arr.imag_data.empty()) {
            return 0.0;
        }
        switch (arr.kind) {
            case MC::Double: {
                auto s = arr.imag_f64();
                return idx < s.size() ? s[idx] : 0.0;
            }
            case MC::Single: {
                auto s = arr.imag_f32();
                return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0;
            }
            default:
                return 0.0;
        }
    }
    switch (arr.kind) {
        case MC::Double:  { auto s = arr.as_f64();     return idx < s.size() ? s[idx] : 0.0; }
        case MC::Single:  { auto s = arr.as_f32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int8:    { auto s = arr.as_i8();      return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint8:   { auto s = arr.as_u8();      return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int16:   { auto s = arr.as_i16();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint16:  { auto s = arr.as_u16();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int32:   { auto s = arr.as_i32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint32:  { auto s = arr.as_u32();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Int64:   { auto s = arr.as_i64();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Uint64:  { auto s = arr.as_u64();     return idx < s.size() ? keel::as<keel::f64>(s[idx]) : 0.0; }
        case MC::Logical: { auto s = arr.as_logical(); return idx < s.size() ? (s[idx] != 0u ? 1.0 : 0.0) : 0.0; }
        default:
            return 0.0;
    }
}

const keel::matfile::MatArray* TraverseMatSubPath(
    const keel::matfile::MatArray& topVar,
    keel::ArrayRef<InspectStep> subSteps
) noexcept {
    const keel::matfile::MatArray* cur = &topVar;
    for (keel::usize i = 0u; i < subSteps.size(); ++i) {
        if (!cur) {
            return nullptr;
        }
        const auto& st = subSteps[i];
        using MC = keel::matfile::MatClass;
        if (cur->kind == MC::Cell) {
            if (st.kind != InspectStepKind::Index) {
                return nullptr;
            }
            auto cellOpt = cur->cell(keel::as<keel::usize>(st.index));
            if (!cellOpt.has_value()) {
                return nullptr;
            }
            cur = &cellOpt.value();
        } else if (cur->kind == MC::Struct || cur->kind == MC::Object) {
            if (st.kind == InspectStepKind::Index) {
                // Next step must be field name on this struct-array element
                if (i + 1u >= subSteps.size() || subSteps[i + 1u].kind != InspectStepKind::Child) {
                    return nullptr;
                }
                auto fldOpt = cur->field(subSteps[i + 1u].name.as_ref(), keel::as<keel::usize>(st.index));
                if (!fldOpt.has_value()) {
                    return nullptr;
                }
                cur = &fldOpt.value();
                ++i;
            } else {
                auto fldOpt = cur->field(st.name.as_ref(), 0u);
                if (!fldOpt.has_value()) {
                    return nullptr;
                }
                cur = &fldOpt.value();
            }
        } else {
            return nullptr;
        }
    }
    return cur;
}

keel::String SummarizeMatArrayPreview(const keel::matfile::MatArray& arr) {
    using MC = keel::matfile::MatClass;
    if (arr.kind == MC::Char) {
        keel::String s = arr.to_utf8();
        if (s.size() > 64u) {
            keel::String trunc = keel::String::from(s.as_ref().substr(0u, 61u));
            trunc.append("...");
            return keel::format("'{}'", trunc.as_ref());
        }
        return keel::format("'{}'", s.as_ref());
    }
    if (arr.is_numeric() || arr.kind == MC::Logical) {
        const keel::usize n = arr.numel();
        if (n == 0u) {
            return keel::String::from("[]");
        }
        if (n == 1u) {
            keel::String re = FormatInspectNumber(ReadMatNumericAt(arr, 0u, false));
            if (arr.is_complex) {
                const keel::f64 im = ReadMatNumericAt(arr, 0u, true);
                return keel::format("{}{}{}i", re.as_ref(), im >= 0.0 ? "+" : "", FormatInspectNumber(im).as_ref());
            }
            return re;
        }
        keel::String out = keel::String::from("[");
        const keel::usize show = n < 4u ? n : 4u;
        for (keel::usize i = 0u; i < show; ++i) {
            if (i > 0u) out.append(", ");
            out.append(FormatInspectNumber(ReadMatNumericAt(arr, i, false)).as_ref());
        }
        if (n > show) {
            out.append(", ...");
        }
        out.push_back(']');
        return out;
    }
    if (arr.kind == MC::Struct || arr.kind == MC::Object) {
        return keel::format("{} fields", arr.num_fields());
    }
    if (arr.kind == MC::Cell) {
        return keel::format("{} cells", arr.num_cells());
    }
    return keel::String::from("<sparse>");
}

#endif // GUIKIT_INSPECTOR_HAS_MATFILE

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)

InspectDType MapHdf5Datatype(const keel::hdf5::Datatype& dt, keel::String& outLabel) {
    using TC = keel::hdf5::TypeClass;
    switch (dt.kind) {
        case TC::FloatingPoint:
            if (dt.byte_size <= 4u) {
                outLabel = keel::String::from("float32");
                return InspectDType::Float32;
            }
            outLabel = keel::String::from("float64");
            return InspectDType::Float64;
        case TC::FixedPoint:
            if (dt.fixed.is_signed) {
                if (dt.byte_size == 1u) { outLabel = keel::String::from("int8"); return InspectDType::Int8; }
                if (dt.byte_size == 2u) { outLabel = keel::String::from("int16"); return InspectDType::Int16; }
                if (dt.byte_size == 4u) { outLabel = keel::String::from("int32"); return InspectDType::Int32; }
                outLabel = keel::String::from("int64");
                return InspectDType::Int64;
            } else {
                if (dt.byte_size == 1u) { outLabel = keel::String::from("uint8"); return InspectDType::UInt8; }
                if (dt.byte_size == 2u) { outLabel = keel::String::from("uint16"); return InspectDType::UInt16; }
                if (dt.byte_size == 4u) { outLabel = keel::String::from("uint32"); return InspectDType::UInt32; }
                outLabel = keel::String::from("uint64");
                return InspectDType::UInt64;
            }
        case TC::String:
            outLabel = dt.str.is_vlen ? keel::String::from("vlen_string")
                                      : keel::format("string[{}]", dt.byte_size);
            return InspectDType::String;
        case TC::VarLen:
            if (dt.str.is_vlen) {
                outLabel = keel::String::from("vlen_string");
                return InspectDType::String;
            }
            outLabel = keel::String::from("vlen_seq");
            return InspectDType::Opaque;
        case TC::Compound:
            outLabel = keel::format("compound({} fields)", dt.members.size());
            return InspectDType::Struct;
        case TC::Enum:
            outLabel = keel::String::from("enum");
            return InspectDType::Int32;
        default:
            outLabel = keel::format("opaque({} B)", dt.byte_size);
            return InspectDType::Opaque;
    }
}

template <typename Holder>
void CollectHdf5Attributes(const Holder& obj, keel::Array<InspectAttribute>& outAttrs) {
    auto namesRes = obj.list_attributes();
    if (!namesRes) {
        return;
    }
    const auto& names = namesRes.value();
    for (keel::usize i = 0u; i < names.size(); ++i) {
        auto attrRes = obj.open_attribute(names[i].as_ref());
        if (!attrRes) {
            continue;
        }
        const auto& attr = attrRes.value();
        keel::String dtLabel{};
        const InspectDType dtype = MapHdf5Datatype(attr.datatype(), dtLabel);
        InspectAttribute ia{};
        ia.key = names[i].clone();
        ia.vrText = keel::move(dtLabel);

        if (dtype == InspectDType::String) {
            if (auto sRes = attr.read_strings()) {
                keel::String joined{};
                for (keel::usize k = 0u; k < sRes.value().size() && k < 8u; ++k) {
                    if (k > 0u) joined.append(", ");
                    joined.append(sRes.value()[k].as_ref());
                }
                ia.valueText = keel::move(joined);
            }
        } else if (attr.datatype().is_numeric()) {
            const keel::usize n = keel::as<keel::usize>(attr.dataspace().extent_numel().value_or(0u));
            if (n > 0u && n <= 16u) {
                if (auto f64Bytes = attr.read_as(keel::hdf5::Datatype::float64())) {
                    const keel::usize count = f64Bytes.value().size() / sizeof(keel::f64);
                    const auto* vals = reinterpret_cast<const keel::f64*>(f64Bytes.value().data());
                    if (count == 1u) {
                        ia.valueText = FormatInspectNumber(vals[0]);
                    } else {
                        keel::String s = keel::String::from("[");
                        for (keel::usize k = 0u; k < count; ++k) {
                            if (k > 0u) s.append(", ");
                            s.append(FormatInspectNumber(vals[k]).as_ref());
                        }
                        s.push_back(']');
                        ia.valueText = keel::move(s);
                    }
                }
            } else {
                ia.valueText = keel::format("<{} elements>", n);
            }
        } else {
            ia.valueText = keel::format("<{} bytes>", attr.datatype().byte_size);
        }
        outAttrs.push_back(keel::move(ia));
    }
}

#endif // GUIKIT_INSPECTOR_HAS_HDF5

} // namespace

// ============================================================================
// FileInspectSource Implementation
// ============================================================================

struct FileInspectSource::Impl {
    static constexpr keel::usize kMaxCachedFiles = 8u;
    static constexpr keel::usize kMaxCachedNodes = 48u;
    static constexpr keel::usize kMaxCachedTiles = 48u;
    static constexpr keel::usize kMaxCachedWindows = 12u;
    static constexpr keel::usize kMaxCachedPlanes = 16u;

    struct LoadedFile {
        keel::String path{};
        DetectedFileKind kind = DetectedFileKind::Unknown;
        bool ok = false;
        keel::String errorMsg{};
        keel::Array<keel::u8> virtualBytes{}; // Non-empty only when VirtualFileReader was used

        // Pre-populated fast store for Audio / CSV / XLS (and root error fallback)
        InMemoryInspectSource memStore{};
        bool usesMemStore = false;

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
        keel::matfile::MatToc matToc{};
        struct CachedMatVar {
            keel::String name{};
            keel::matfile::MatArray array{};
        };
        keel::Array<CachedMatVar> matVars{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
        keel::hdf5::File h5File{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
        keel::audiofile::AudioHeader audioHdr{};
        InspectSignalMeta audioMeta{};
        keel::Array<InspectAttribute> audioAttrs{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
        keel::imagefile::ImageInfo imgInfo{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
        keel::dicom::Document dicomDoc{};
        keel::dicom::PixelBuffer dicomPixels{};
        bool dicomPixelsDecoded = false;
        InspectImageMeta dicomMeta{};
        keel::Array<InspectAttribute> dicomTags{};
#endif
    };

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
        Plane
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
    };

    mutable keel::Mutex mutex{};
    keel::CondVar cv{};
    keel::Thread worker{};
    bool asyncEnabled = false;
    bool stopWorker = false;
    VirtualFileReader virtualReader{};

    keel::Atomic<keel::u32> dirtyFlag{0u};
    keel::u64 generation = 1u;

    keel::Array<keel::UniquePtr<LoadedFile>> files{};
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

            // Execute job while holding mutex only for shared file-cache mutation/lookup.
            {
                keel::LockGuard lock(mutex);
                ExecuteJobLocked(job);
                for (keel::usize i = 0u; i < inFlightKeys.size(); ++i) {
                    if (inFlightKeys[i] == job.jobKey) {
                        inFlightKeys.erase(i);
                        break;
                    }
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

    LoadedFile& EnsureFileLoadedLocked(keel::StringRef path) {
        for (keel::usize i = 0u; i < files.size(); ++i) {
            if (files[i]->path.as_ref() == path) {
                return *files[i];
            }
        }
        if (files.size() >= kMaxCachedFiles) {
            files.erase(0u);
        }
        auto lf = keel::make_unique<LoadedFile>();
        lf->path = keel::String::from(path);
        OpenLoadedFileLocked(*lf);
        files.push_back(keel::move(lf));
        return *files.back();
    }

    keel::Result<keel::Array<keel::u8>> ReadAllBytesLocked(keel::StringRef path) {
        if (virtualReader) {
            return virtualReader(path);
        }
        return keel::fs_read_file(path);
    }

    void OpenLoadedFileLocked(LoadedFile& lf) {
        keel::Array<keel::u8> magicBuf{};
        const bool useVirtual = static_cast<bool>(virtualReader);
        if (useVirtual) {
            auto bytesRes = virtualReader(lf.path.as_ref());
            if (!bytesRes) {
                lf.ok = false;
                lf.errorMsg = keel::format("Failed to read '{}'", lf.path.as_ref());
                return;
            }
            lf.virtualBytes = keel::move(bytesRes.value());
            const keel::usize prefixLen = lf.virtualBytes.size() < 512u ? lf.virtualBytes.size() : 512u;
            lf.kind = DetectByMagicAndExt(lf.path.as_ref(), keel::ByteRef(lf.virtualBytes.data(), prefixLen));
        } else {
            auto fr = keel::FileReader::open(lf.path.as_ref());
            if (!fr) {
                lf.ok = false;
                lf.errorMsg = keel::format("Cannot open file '{}'", lf.path.as_ref());
                return;
            }
            magicBuf.resize(512u);
            auto nRes = fr.value().read_at(0u, keel::MutByteRef(magicBuf.data(), magicBuf.size()));
            const keel::usize got = nRes ? nRes.value() : 0u;
            lf.kind = DetectByMagicAndExt(lf.path.as_ref(), keel::ByteRef(magicBuf.data(), got));
        }

        const keel::StringRef baseName = keel::path_basename(lf.path.as_ref());
        switch (lf.kind) {
            case DetectedFileKind::Mat: {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
                auto tocRes = !lf.virtualBytes.empty()
                    ? keel::matfile::decode_toc(lf.virtualBytes.as_ref())
                    : keel::matfile::read_file_toc(lf.path.as_ref());
                if (!tocRes) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to parse MAT table of contents");
                    return;
                }
                lf.matToc = keel::move(tocRes.value());
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Hdf5: {
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
                auto h5Res = !lf.virtualBytes.empty()
                    ? keel::hdf5::File::open_bytes(lf.virtualBytes.as_ref())
                    : keel::hdf5::File::open(lf.path.as_ref());
                if (!h5Res) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to open HDF5 container");
                    return;
                }
                lf.h5File = keel::move(h5Res.value());
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Audio: {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
                auto hdrRes = !lf.virtualBytes.empty()
                    ? keel::audiofile::read_audio_header(lf.virtualBytes.as_ref())
                    : keel::audiofile::read_audio_header_file(lf.path.as_ref());
                if (!hdrRes) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to read audio stream header");
                    return;
                }
                lf.audioHdr = keel::move(hdrRes.value());
                const auto& info = lf.audioHdr.info;

                const keel::String extLower = LowerExtension(lf.path.as_ref());
                keel::String extUpper = extLower.empty()
                    ? keel::String::from(keel::audiofile::audio_format_name(info.format))
                    : extLower.clone();
                for (keel::usize i = 0u; i < extUpper.size(); ++i) {
                    if (extUpper[i] >= 'a' && extUpper[i] <= 'z') {
                        extUpper[i] = keel::as<char>(extUpper[i] - 'a' + 'A');
                    }
                }

                InspectSignalMeta sm{};
                sm.sampleRate = info.sample_rate > 1.0 ? info.sample_rate : 48000.0;
                sm.totalFrames = info.total_frames;
                sm.channels = info.channels > 0u ? info.channels : 1u;
                sm.bitsPerSample = info.bits_per_sample > 0u ? info.bits_per_sample : 16u;
                sm.durationSec = info.duration_sec > 0.0
                    ? info.duration_sec
                    : (keel::as<keel::f64>(sm.totalFrames) / sm.sampleRate);
                sm.formatLabel = extUpper.clone();
                if (sm.channels == 2u) {
                    sm.channelNames.push_back(keel::String::from("Left"));
                    sm.channelNames.push_back(keel::String::from("Right"));
                } else {
                    for (keel::u32 c = 0u; c < sm.channels; ++c) {
                        sm.channelNames.push_back(keel::format("Ch {}", c + 1u));
                    }
                }

                // Lightweight non-allocating overview envelope:
                // - Short files (<= 65536 frames): exact 128-bucket scan over single small decode.
                // - Large seekable files (multi-GB WAV/W64/RF64/FLAC/AIFF): 64 seeked 256-frame probes (< 128 KiB total I/O).
                if (sm.totalFrames > 0u && sm.channels > 0u) {
                    if (sm.totalFrames <= 65536u) {
                        keel::audiofile::AudioDecodeOptions dopts{};
                        dopts.start_frame = 0u;
                        dopts.end_frame = sm.totalFrames;
                        dopts.read_metadata = false;
                        dopts.layout = keel::audiofile::ChannelLayout::Planar;
                        auto ovRes = !lf.virtualBytes.empty()
                            ? keel::audiofile::decode_audio(lf.virtualBytes.as_ref(), dopts)
                            : keel::audiofile::read_audio(lf.path.as_ref(), dopts);
                        if (ovRes && ovRes.value().frames > 0u) {
                            const auto& buf = ovRes.value();
                            const keel::u32 cols = buf.frames < 128u ? keel::as<keel::u32>(buf.frames) : 128u;
                            sm.overviewCols = cols;
                            sm.overviewBuckets.resize(keel::as<keel::usize>(sm.channels) * cols);
                            const auto f64s = buf.samples_f64();
                            for (keel::u32 ch = 0u; ch < sm.channels && ch < buf.channels; ++ch) {
                                const keel::usize chBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(buf.frames);
                                for (keel::u32 col = 0u; col < cols; ++col) {
                                    const keel::usize f0 = (keel::as<keel::usize>(col) * keel::as<keel::usize>(buf.frames)) / cols;
                                    keel::usize f1 = (keel::as<keel::usize>(col + 1u) * keel::as<keel::usize>(buf.frames)) / cols;
                                    if (f1 <= f0) f1 = f0 + 1u;
                                    keel::f32 lo = 1.0f;
                                    keel::f32 hi = -1.0f;
                                    for (keel::usize f = f0; f < f1 && f < buf.frames; ++f) {
                                        const keel::f32 s = keel::as<keel::f32>(f64s[chBase + f]);
                                        if (s < lo) lo = s;
                                        if (s > hi) hi = s;
                                    }
                                    if (lo > hi) { lo = 0.0f; hi = 0.0f; }
                                    sm.overviewBuckets[keel::as<keel::usize>(ch) * cols + col] = SignalOverviewBucket{lo, hi};
                                }
                            }
                        }
                    } else if (lf.audioHdr.is_seekable) {
                        constexpr keel::u32 kProbeCols = 64u;
                        constexpr keel::u64 kProbeFrames = 256u;
                        sm.overviewCols = kProbeCols;
                        sm.overviewBuckets.resize(keel::as<keel::usize>(sm.channels) * kProbeCols);
                        for (keel::u32 col = 0u; col < kProbeCols; ++col) {
                            const keel::u64 pStart = (keel::as<keel::u64>(col) * sm.totalFrames) / kProbeCols;
                            const keel::u64 pEnd = (pStart + kProbeFrames < sm.totalFrames)
                                ? (pStart + kProbeFrames)
                                : sm.totalFrames;
                            keel::audiofile::AudioDecodeOptions dopts{};
                            dopts.start_frame = pStart;
                            dopts.end_frame = pEnd;
                            dopts.read_metadata = false;
                            dopts.layout = keel::audiofile::ChannelLayout::Planar;
                            auto prRes = !lf.virtualBytes.empty()
                                ? keel::audiofile::decode_audio(lf.virtualBytes.as_ref(), dopts)
                                : keel::audiofile::read_audio(lf.path.as_ref(), dopts);
                            if (prRes && prRes.value().frames > 0u) {
                                const auto& buf = prRes.value();
                                const auto f64s = buf.samples_f64();
                                for (keel::u32 ch = 0u; ch < sm.channels && ch < buf.channels; ++ch) {
                                    const keel::usize chBase = keel::as<keel::usize>(ch) * keel::as<keel::usize>(buf.frames);
                                    keel::f32 lo = 1.0f;
                                    keel::f32 hi = -1.0f;
                                    for (keel::usize f = 0u; f < buf.frames; ++f) {
                                        const keel::f32 s = keel::as<keel::f32>(f64s[chBase + f]);
                                        if (s < lo) lo = s;
                                        if (s > hi) hi = s;
                                    }
                                    if (lo > hi) { lo = 0.0f; hi = 0.0f; }
                                    sm.overviewBuckets[keel::as<keel::usize>(ch) * kProbeCols + col] = SignalOverviewBucket{lo, hi};
                                }
                            }
                        }
                    }
                }

                lf.audioMeta = keel::move(sm);
                lf.audioAttrs.clear();
                PushAttr(lf.audioAttrs, "File", baseName);
                PushAttr(lf.audioAttrs, "Format", extUpper.as_ref());
                if (!info.compression_method.empty()) {
                    PushAttr(lf.audioAttrs, "Encoding", info.compression_method.as_ref());
                }
                PushAttr(lf.audioAttrs, "SampleRateHz", FormatInspectNumber(lf.audioMeta.sampleRate).as_ref());
                PushAttr(lf.audioAttrs, "Channels", keel::format("{}", lf.audioMeta.channels).as_ref());
                PushAttr(lf.audioAttrs, "Frames", keel::format("{}", lf.audioMeta.totalFrames).as_ref());
                PushAttr(lf.audioAttrs, "DurationSec", keel::format("{:.3f}", lf.audioMeta.durationSec).as_ref());
                PushAttr(lf.audioAttrs, "BitsPerSample", keel::format("{}", lf.audioMeta.bitsPerSample).as_ref());
                if (!info.metadata.title.empty()) {
                    PushAttr(lf.audioAttrs, "Title", info.metadata.title.as_ref());
                }
                if (!info.metadata.artist.empty()) {
                    PushAttr(lf.audioAttrs, "Artist", info.metadata.artist.as_ref());
                }
                if (!info.metadata.comment.empty()) {
                    PushAttr(lf.audioAttrs, "Comment", info.metadata.comment.as_ref());
                }

                lf.usesMemStore = false;
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Image: {
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
                auto infoRes = !lf.virtualBytes.empty()
                    ? keel::imagefile::peek_image(lf.virtualBytes.as_ref())
                    : keel::imagefile::peek_image_file(lf.path.as_ref());
                if (!infoRes) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to inspect image header");
                    return;
                }
                lf.imgInfo = infoRes.value();
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Dicom: {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
                if (lf.virtualBytes.empty()) {
                    auto bytesRes = ReadAllBytesLocked(lf.path.as_ref());
                    if (!bytesRes) {
                        lf.ok = false;
                        lf.errorMsg = keel::String::from("Failed to read DICOM file");
                        return;
                    }
                    lf.virtualBytes = keel::move(bytesRes.value());
                }
                auto docRes = keel::dicom::parse_dicom(lf.virtualBytes.as_ref());
                if (!docRes) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to parse DICOM dataset");
                    return;
                }
                lf.dicomDoc = keel::move(docRes.value());
                PopulateDicomMetadata(lf);
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Csv: {
#if defined(GUIKIT_INSPECTOR_HAS_CSV)
                auto bytesRes = !lf.virtualBytes.empty()
                    ? keel::Result<keel::Array<keel::u8>>(lf.virtualBytes.clone())
                    : ReadAllBytesLocked(lf.path.as_ref());
                if (!bytesRes) {
                    lf.ok = false;
                    lf.errorMsg = keel::String::from("Failed to read CSV file");
                    return;
                }
                const keel::StringRef text(
                    reinterpret_cast<const char*>(bytesRes.value().data()),
                    bytesRes.value().size()
                );
                keel::csv::GridReadOptions gopts{};
                if (LowerExtension(lf.path.as_ref()) == "tsv") {
                    gopts.delimiter = '\t';
                }
                keel::csv::Grid grid = keel::csv::read_grid(text, gopts);
                PopulateTableFromCsvGrid(lf, baseName, grid);
                lf.usesMemStore = true;
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Xls: {
#if defined(GUIKIT_INSPECTOR_HAS_XLS)
                if (lf.virtualBytes.empty()) {
                    auto bytesRes = ReadAllBytesLocked(lf.path.as_ref());
                    if (!bytesRes) {
                        lf.ok = false;
                        lf.errorMsg = keel::String::from("Failed to read workbook");
                        return;
                    }
                    lf.virtualBytes = keel::move(bytesRes.value());
                }
                PopulateWorkbookIntoMemStore(lf, baseName);
                lf.usesMemStore = true;
                lf.ok = true;
                return;
#else
                break;
#endif
            }
            case DetectedFileKind::Unknown:
                break;
        }
        lf.ok = false;
        lf.errorMsg = keel::format("Unsupported file format: '{}'", baseName);
    }

#if defined(GUIKIT_INSPECTOR_HAS_CSV)
    static void PopulateTableFromCsvGrid(LoadedFile& lf, keel::StringRef title, const keel::csv::Grid& grid) {
        if (grid.rows == 0u || grid.cols == 0u) {
            keel::Array<InspectTableColumn> emptyCols{};
            keel::Array<keel::String> emptyCells{};
            lf.memStore.PutTable(lf.path.as_ref(), {}, title, emptyCols.as_ref(), 0u, emptyCells.as_ref());
            return;
        }
        bool firstRowIsHeader = grid.rows >= 2u;
        if (firstRowIsHeader) {
            bool anyTextHeader = false;
            for (keel::usize c = 0u; c < grid.cols; ++c) {
                const keel::StringRef s = grid.cells[0][c].text.as_ref().trim();
                if (!s.empty() && !keel::parse_f64(s)) {
                    anyTextHeader = true;
                }
            }
            firstRowIsHeader = anyTextHeader;
        }

        keel::Array<InspectTableColumn> cols{};
        cols.reserve(grid.cols);
        for (keel::usize c = 0u; c < grid.cols; ++c) {
            InspectTableColumn col{};
            if (firstRowIsHeader && !grid.cells[0][c].text.empty()) {
                col.name = grid.cells[0][c].text.clone();
            } else {
                col.name = keel::format("Col {}", c + 1u);
            }
            cols.push_back(keel::move(col));
        }

        const keel::usize startRow = firstRowIsHeader ? 1u : 0u;
        const keel::usize dataRows = grid.rows - startRow;
        keel::Array<keel::String> cells{};
        cells.resize(dataRows * grid.cols);
        for (keel::usize r = 0u; r < dataRows; ++r) {
            for (keel::usize c = 0u; c < grid.cols; ++c) {
                cells[r * grid.cols + c] = grid.cells[startRow + r][c].text.clone();
            }
        }
        lf.memStore.PutTable(
            lf.path.as_ref(),
            {},
            title,
            cols.as_ref(),
            keel::as<keel::u64>(dataRows),
            cells.as_ref()
        );
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_XLS)
    static void PopulateWorkbookIntoMemStore(LoadedFile& lf, keel::StringRef title) {
        // Probe up to 16 1-based worksheet indices.
        keel::Array<keel::xls::SheetGrid> sheets{};
        for (keel::i32 idx = 1; idx <= 16; ++idx) {
            keel::xls::SheetSelector sel{};
            sel.index_1based = idx;
            keel::xls::SheetGrid sg = keel::xls::read_workbook(lf.virtualBytes.as_ref(), sel);
            if (sg.rows == 0u && sg.cols == 0u) {
                break;
            }
            sheets.push_back(keel::move(sg));
        }

        auto registerSheet = [&](keel::ArrayRef<InspectStep> sheetPath,
                                 keel::StringRef sheetTitle,
                                 const keel::xls::SheetGrid& sg) {
            const bool hdr = sg.rows >= 2u;
            keel::Array<InspectTableColumn> cols{};
            cols.reserve(sg.cols);
            for (keel::usize c = 0u; c < sg.cols; ++c) {
                InspectTableColumn col{};
                if (hdr && sg.cells[0][c].present && !sg.cells[0][c].text.empty()) {
                    col.name = sg.cells[0][c].text.clone();
                } else {
                    col.name = keel::format("Col {}", c + 1u);
                }
                cols.push_back(keel::move(col));
            }
            const keel::usize r0 = hdr ? 1u : 0u;
            const keel::usize dataRows = sg.rows > r0 ? (sg.rows - r0) : 0u;
            keel::Array<keel::String> cells{};
            cells.resize(dataRows * sg.cols);
            for (keel::usize r = 0u; r < dataRows; ++r) {
                for (keel::usize c = 0u; c < sg.cols; ++c) {
                    cells[r * sg.cols + c] = sg.cells[r0 + r][c].text.clone();
                }
            }
            lf.memStore.PutTable(
                lf.path.as_ref(),
                sheetPath,
                sheetTitle,
                cols.as_ref(),
                keel::as<keel::u64>(dataRows),
                cells.as_ref()
            );
        };

        if (sheets.size() <= 1u) {
            keel::xls::SheetGrid empty{};
            registerSheet({}, title, sheets.empty() ? empty : sheets[0]);
            return;
        }

        keel::Array<InspectChildItem> children{};
        for (keel::usize i = 0u; i < sheets.size(); ++i) {
            keel::String sname = keel::format("Sheet{}", i + 1u);
            InspectStep st{};
            st.kind = InspectStepKind::Child;
            st.name = sname.clone();
            InspectChildItem item{};
            item.name = sname.clone();
            item.step = st.Clone();
            item.kind = InspectNodeKind::Table;
            item.dtype = InspectDType::Table;
            item.typeLabel = keel::String::from("worksheet");
            item.dimsLabel = keel::format("{}x{}", sheets[i].rows, sheets[i].cols);
            item.preview = keel::String::from("Spreadsheet table");
            children.push_back(keel::move(item));

            InspectStep pathArr[1] = {st.Clone()};
            registerSheet(keel::ArrayRef<InspectStep>(pathArr, 1u), sname.as_ref(), sheets[i]);
        }
        lf.memStore.PutContainer(lf.path.as_ref(), {}, title, "WORKBOOK", children.as_ref());
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
    static void AppendDicomElementTags(
        const keel::dicom::Dataset& ds,
        keel::Array<InspectAttribute>& outTags
    ) {
        for (keel::usize i = 0u; i < ds.elements.size(); ++i) {
            const auto& el = ds.elements[i];
            if (el.tag.group == 0x7FE0u && el.tag.element == 0x0010u) {
                InspectAttribute px{};
                px.tagText = keel::String::from("(7FE0,0010)");
                px.key = keel::String::from("PixelData");
                px.vrText = keel::String::from(keel::dicom::vr_to_string(el.vr));
                px.valueText = keel::format("<{} bytes pixel payload>", el.raw_length);
                outTags.push_back(keel::move(px));
                continue;
            }
            InspectAttribute attr{};
            attr.tagText = keel::format("({:04X},{:04X})", el.tag.group, el.tag.element);
            if (const auto* dict = keel::dicom::lookup_tag(el.tag)) {
                attr.key = keel::String::from(dict->keyword);
            } else if (el.tag.is_private()) {
                attr.key = keel::String::from("PrivateTag");
            } else {
                attr.key = attr.tagText.clone();
            }
            attr.vrText = keel::String::from(keel::dicom::vr_to_string(el.vr));
            attr.valueText = keel::dicom::element_to_string(el);
            if (attr.valueText.size() > 160u) {
                keel::String trunc = keel::String::from(attr.valueText.as_ref().substr(0u, 157u));
                trunc.append("...");
                attr.valueText = keel::move(trunc);
            }
            outTags.push_back(keel::move(attr));
        }
    }

    static void PopulateDicomMetadata(LoadedFile& lf) {
        using keel::dicom::Tag;
        const auto& ds = lf.dicomDoc.dataset;
        auto& meta = lf.dicomMeta;
        meta = InspectImageMeta{};
        meta.isDicom = true;
        meta.formatLabel = keel::String::from("DICOM");
        meta.sampleFormat = ImageSampleFormat::Float32;
        meta.height = ds.get_u32(Tag{0x0028u, 0x0010u}).value_or(0u);
        meta.width = ds.get_u32(Tag{0x0028u, 0x0011u}).value_or(0u);
        meta.channels = ds.get_u32(Tag{0x0028u, 0x0002u}).value_or(1u);
        meta.pageCount = ds.get_u32(Tag{0x0028u, 0x0008u}).value_or(1u);
        if (meta.pageCount == 0u) {
            meta.pageCount = 1u;
        }
        meta.bitsPerSample = keel::as<keel::u16>(ds.get_u32(Tag{0x0028u, 0x0101u}).value_or(16u));

        meta.modality = ds.get_string(Tag{0x0008u, 0x0060u}).value_or(keel::String::from("OT"));
        meta.patientName = ds.get_string(Tag{0x0010u, 0x0010u}).value_or(keel::String{});
        meta.patientId = ds.get_string(Tag{0x0010u, 0x0020u}).value_or(keel::String{});
        meta.studyDescription = ds.get_string(Tag{0x0008u, 0x1030u}).value_or(keel::String{});
        meta.seriesDescription = ds.get_string(Tag{0x0008u, 0x103Eu}).value_or(keel::String{});
        meta.colorSpaceLabel = ds.get_string(Tag{0x0028u, 0x0004u}).value_or(keel::String::from("MONOCHROME2"));
        meta.transferSyntaxLabel = keel::String::from(keel::dicom::transfer_syntax_uid(lf.dicomDoc.transfer_syntax));

        const auto spacing = ds.get_f64_array(Tag{0x0028u, 0x0030u});
        if (spacing.size() >= 2u) {
            meta.pixelSpacingRowMm = spacing[0];
            meta.pixelSpacingColMm = spacing[1];
        }
        meta.sliceThicknessMm = ds.get_f64(Tag{0x0018u, 0x0050u}).value_or(0.0);

        const auto interceptOpt = ds.get_f64(Tag{0x0028u, 0x1052u});
        const auto slopeOpt = ds.get_f64(Tag{0x0028u, 0x1053u});
        if (interceptOpt.has_value() || slopeOpt.has_value()) {
            meta.hasRescale = true;
            meta.rescaleIntercept = interceptOpt.value_or(0.0);
            meta.rescaleSlope = slopeOpt.value_or(1.0);
            if (meta.rescaleSlope == 0.0) {
                meta.rescaleSlope = 1.0;
            }
        }
        if (meta.modality.as_ref().trim() == "CT" || meta.hasRescale) {
            meta.unitLabel = keel::String::from("HU");
        }

        const auto wcArr = ds.get_f64_array(Tag{0x0028u, 0x1050u});
        const auto wwArr = ds.get_f64_array(Tag{0x0028u, 0x1051u});
        if (!wcArr.empty() && !wwArr.empty() && wwArr[0] > 0.0) {
            meta.hasDefaultWindow = true;
            meta.defaultWindowCenter = keel::as<keel::f32>(wcArr[0]);
            meta.defaultWindowWidth = keel::as<keel::f32>(wwArr[0]);
            InspectWindowPreset hdrPreset{};
            hdrPreset.label = keel::String::from("DICOM Header");
            hdrPreset.windowWidth = meta.defaultWindowWidth;
            hdrPreset.windowCenter = meta.defaultWindowCenter;
            meta.presets.push_back(keel::move(hdrPreset));
        }

        if (meta.modality.as_ref().trim() == "CT" || meta.hasRescale) {
            auto addPreset = [&](keel::StringRef lbl, keel::f32 ww, keel::f32 wc) {
                InspectWindowPreset p{};
                p.label = keel::String::from(lbl);
                p.windowWidth = ww;
                p.windowCenter = wc;
                meta.presets.push_back(keel::move(p));
            };
            addPreset("Brain", 80.0f, 40.0f);
            addPreset("Abdomen", 400.0f, 50.0f);
            addPreset("Lung", 1500.0f, -600.0f);
            addPreset("Bone", 2000.0f, 400.0f);
            addPreset("Mediastinum", 350.0f, 50.0f);
        }

        AppendDicomElementTags(lf.dicomDoc.meta, lf.dicomTags);
        AppendDicomElementTags(lf.dicomDoc.dataset, lf.dicomTags);
    }

    static bool EnsureDicomPixelsLocked(LoadedFile& lf) {
        if (lf.dicomPixelsDecoded) {
            return !lf.dicomPixels.empty();
        }
        lf.dicomPixelsDecoded = true;
        auto pxRes = keel::dicom::decode_dicom_pixels(lf.dicomDoc);
        if (!pxRes) {
            return false;
        }
        lf.dicomPixels = keel::move(pxRes.value());
        if (lf.dicomPixels.frames > 0u) {
            lf.dicomMeta.pageCount = lf.dicomPixels.frames;
        }
        if (lf.dicomPixels.cols > 0u) {
            lf.dicomMeta.width = lf.dicomPixels.cols;
        }
        if (lf.dicomPixels.rows > 0u) {
            lf.dicomMeta.height = lf.dicomPixels.rows;
        }
        return !lf.dicomPixels.empty();
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    const keel::matfile::MatArray* EnsureMatTopVarLocked(LoadedFile& lf, keel::StringRef varName) {
        for (keel::usize i = 0u; i < lf.matVars.size(); ++i) {
            if (lf.matVars[i].name.as_ref() == varName) {
                return &lf.matVars[i].array;
            }
        }
        auto varRes = !lf.virtualBytes.empty()
            ? keel::matfile::decode_variable(lf.virtualBytes.as_ref(), varName)
            : keel::matfile::read_file_variable(lf.path.as_ref(), varName);
        if (!varRes) {
            return nullptr;
        }
        if (lf.matVars.size() >= 12u) {
            lf.matVars.erase(0u);
        }
        LoadedFile::CachedMatVar slot{};
        slot.name = keel::String::from(varName);
        slot.array = keel::move(varRes.value().value);
        lf.matVars.push_back(keel::move(slot));
        return &lf.matVars.back().array;
    }
#endif

    // ------------------------------------------------------------------------
    // Synchronous Compute Helpers (executed under mutex)
    // ------------------------------------------------------------------------

    InspectNodeSnapshot ComputeNodeLocked(keel::StringRef rootUri, keel::ArrayRef<InspectStep> path) {
        LoadedFile& lf = EnsureFileLoadedLocked(rootUri);
        if (!lf.ok) {
            InspectNodeSnapshot err{};
            err.ok = false;
            err.errorMsg = lf.errorMsg.clone();
            return err;
        }
        if (lf.usesMemStore) {
            InspectNodeSnapshot snap{};
            bool dummy = false;
            lf.memStore.QueryNode(rootUri, path, snap, dummy);
            return snap;
        }

        const keel::StringRef baseName = keel::path_basename(rootUri);
        switch (lf.kind) {
            case DetectedFileKind::Mat: {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
                return ComputeMatNodeLocked(lf, baseName, path);
#else
                break;
#endif
            }
            case DetectedFileKind::Hdf5: {
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
                return ComputeHdf5NodeLocked(lf, baseName, path);
#else
                break;
#endif
            }
            case DetectedFileKind::Audio: {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
                InspectNodeSnapshot snap{};
                snap.ok = true;
                snap.kind = InspectNodeKind::Signal;
                snap.title = keel::String::from(baseName);
                snap.formatBadge = lf.audioMeta.formatLabel.clone();
                snap.canViewAsSignal = true;
                snap.canViewAsTensor = true;
                snap.canViewAsContainer = true;
                snap.signal = lf.audioMeta.Clone();
                snap.tensor.dtype = InspectDType::Float32;
                snap.tensor.dims.push_back(lf.audioMeta.totalFrames);
                snap.tensor.dims.push_back(keel::as<keel::u64>(lf.audioMeta.channels));
                snap.tensor.readOnly = true;
                snap.attributes.reserve(lf.audioAttrs.size());
                for (keel::usize i = 0u; i < lf.audioAttrs.size(); ++i) {
                    snap.attributes.push_back(lf.audioAttrs[i].Clone());
                }
                snap.subtitle = keel::format(
                    "{} ch @ {:.0f} Hz ({:.2f} s, {}-bit)",
                    lf.audioMeta.channels,
                    lf.audioMeta.sampleRate,
                    lf.audioMeta.durationSec,
                    lf.audioMeta.bitsPerSample
                );
                return snap;
#else
                break;
#endif
            }
            case DetectedFileKind::Image: {
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
                InspectNodeSnapshot snap{};
                snap.ok = true;
                snap.kind = InspectNodeKind::Image;
                snap.title = keel::String::from(baseName);
                const keel::String ext = LowerExtension(rootUri);
                snap.formatBadge = ext.empty() ? keel::String::from("IMAGE") : ext.clone();
                for (keel::usize i = 0u; i < snap.formatBadge.size(); ++i) {
                    if (snap.formatBadge[i] >= 'a' && snap.formatBadge[i] <= 'z') {
                        snap.formatBadge[i] = keel::as<char>(snap.formatBadge[i] - 'a' + 'A');
                    }
                }
                snap.canViewAsImage = true;
                snap.canViewAsTensor = true;
                snap.canViewAsContainer = true;

                auto& im = snap.image;
                im.width = lf.imgInfo.width;
                im.height = lf.imgInfo.height;
                im.channels = lf.imgInfo.channels > 0u ? lf.imgInfo.channels : 1u;
                im.pageCount = lf.imgInfo.page_count > 0u ? lf.imgInfo.page_count : 1u;
                im.bitsPerSample = lf.imgInfo.bits_per_sample > 0u ? lf.imgInfo.bits_per_sample : 8u;
                if (lf.imgInfo.sample_type == keel::imagefile::SampleType::F32 ||
                    lf.imgInfo.sample_type == keel::imagefile::SampleType::F64) {
                    im.sampleFormat = ImageSampleFormat::Float32;
                    snap.tensor.dtype = InspectDType::Float32;
                } else if (im.bitsPerSample > 8u && !lf.imgInfo.has_palette) {
                    im.sampleFormat = ImageSampleFormat::UInt16;
                    snap.tensor.dtype = InspectDType::UInt16;
                } else {
                    im.sampleFormat = ImageSampleFormat::UInt8;
                    snap.tensor.dtype = InspectDType::UInt8;
                    if (lf.imgInfo.has_palette && im.channels < 3u) {
                        im.channels = 3u;
                    }
                }
                im.formatLabel = snap.formatBadge.clone();
                im.colorSpaceLabel = keel::String::from(
                    im.channels == 1u ? "Grayscale" : (im.channels == 3u ? "RGB" : "RGBA")
                );

                snap.tensor.dims.push_back(keel::as<keel::u64>(im.height));
                snap.tensor.dims.push_back(keel::as<keel::u64>(im.width));
                if (im.channels > 1u) {
                    snap.tensor.dims.push_back(keel::as<keel::u64>(im.channels));
                }
                if (im.pageCount > 1u) {
                    snap.tensor.dims.push_back(keel::as<keel::u64>(im.pageCount));
                }
                snap.tensor.readOnly = true;
                snap.subtitle = keel::format(
                    "{}x{} ({}-bit {}, {} page{})",
                    im.width,
                    im.height,
                    im.bitsPerSample,
                    im.colorSpaceLabel.as_ref(),
                    im.pageCount,
                    im.pageCount == 1u ? "" : "s"
                );

                PushAttr(snap.attributes, "Dimensions", keel::format("{} x {}", im.width, im.height).as_ref());
                PushAttr(snap.attributes, "Channels", keel::format("{}", im.channels).as_ref());
                PushAttr(snap.attributes, "BitsPerSample", keel::format("{}", im.bitsPerSample).as_ref());
                PushAttr(snap.attributes, "Pages", keel::format("{}", im.pageCount).as_ref());
                PushAttr(snap.attributes, "ExifOrientation", keel::format("{}", lf.imgInfo.exif_orientation).as_ref());
                return snap;
#else
                break;
#endif
            }
            case DetectedFileKind::Dicom: {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
                InspectNodeSnapshot snap{};
                snap.ok = true;
                snap.kind = InspectNodeKind::Dicom;
                snap.title = !lf.dicomMeta.seriesDescription.empty()
                    ? lf.dicomMeta.seriesDescription.clone()
                    : keel::String::from(baseName);
                snap.formatBadge = keel::String::from("DICOM");
                snap.canViewAsDicom = true;
                snap.canViewAsImage = true;
                snap.canViewAsTensor = true;
                snap.canViewAsContainer = true;
                snap.image = lf.dicomMeta.Clone();
                snap.attributes.reserve(lf.dicomTags.size());
                for (keel::usize i = 0u; i < lf.dicomTags.size(); ++i) {
                    snap.attributes.push_back(lf.dicomTags[i].Clone());
                }
                snap.tensor.dtype = InspectDType::Float32;
                snap.tensor.dims.push_back(keel::as<keel::u64>(lf.dicomMeta.height));
                snap.tensor.dims.push_back(keel::as<keel::u64>(lf.dicomMeta.width));
                if (lf.dicomMeta.pageCount > 1u) {
                    snap.tensor.dims.push_back(keel::as<keel::u64>(lf.dicomMeta.pageCount));
                }
                snap.tensor.readOnly = true;
                snap.subtitle = keel::format(
                    "{} {}x{} ({} slice{}, {} tags)",
                    lf.dicomMeta.modality.as_ref(),
                    lf.dicomMeta.width,
                    lf.dicomMeta.height,
                    lf.dicomMeta.pageCount,
                    lf.dicomMeta.pageCount == 1u ? "" : "s",
                    lf.dicomTags.size()
                );
                return snap;
#else
                break;
#endif
            }
            default:
                break;
        }
        InspectNodeSnapshot err{};
        err.errorMsg = keel::String::from("Format handler unavailable");
        return err;
    }

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    InspectNodeSnapshot ComputeMatNodeLocked(
        LoadedFile& lf,
        keel::StringRef baseName,
        keel::ArrayRef<InspectStep> path
    ) {
        InspectNodeSnapshot snap{};
        if (path.empty()) {
            snap.ok = true;
            snap.kind = InspectNodeKind::Container;
            snap.title = keel::String::from(baseName);
            const char* verStr = "MAT v7";
            if (lf.matToc.version == keel::matfile::MatVersion::V4) verStr = "MAT v4";
            else if (lf.matToc.version == keel::matfile::MatVersion::V6) verStr = "MAT v6";
            else if (lf.matToc.version == keel::matfile::MatVersion::V73) verStr = "MAT v7.3";
            snap.formatBadge = keel::String::from(verStr);
            snap.canViewAsContainer = true;
            snap.subtitle = keel::format("{} variables", lf.matToc.vars.size());

            if (!lf.matToc.header_text.empty()) {
                PushAttr(snap.attributes, "Header", lf.matToc.header_text.as_ref().trim());
            }
            PushAttr(snap.attributes, "Version", verStr);
            PushAttr(snap.attributes, "Endian", lf.matToc.big_endian ? "Big-Endian" : "Little-Endian");

            for (keel::usize i = 0u; i < lf.matToc.vars.size(); ++i) {
                const auto& v = lf.matToc.vars[i];
                InspectChildItem item{};
                item.name = v.name.clone();
                item.step.kind = InspectStepKind::Child;
                item.step.name = v.name.clone();
                item.dtype = MapMatClass(v.kind, v.is_complex);
                item.kind = (v.kind == keel::matfile::MatClass::Struct ||
                             v.kind == keel::matfile::MatClass::Cell ||
                             v.kind == keel::matfile::MatClass::Object)
                    ? InspectNodeKind::Container
                    : InspectNodeKind::Tensor;
                item.typeLabel = !v.class_name.empty()
                    ? v.class_name.clone()
                    : keel::String::from(InspectDTypeName(item.dtype));
                item.dimsLabel = FormatMatDims(v.dims.as_ref());
                item.byteSize = keel::as<keel::u64>(v.approx_uncompressed_bytes);
                snap.children.push_back(keel::move(item));
            }
            return snap;
        }

        const auto* topArr = EnsureMatTopVarLocked(lf, path[0].name.as_ref());
        if (!topArr) {
            snap.errorMsg = keel::format("Variable '{}' not found", path[0].name.as_ref());
            return snap;
        }
        const auto* arr = TraverseMatSubPath(*topArr, path.slice(1u, path.size() - 1u));
        if (!arr) {
            snap.errorMsg = keel::String::from("Invalid MAT nested path");
            return snap;
        }

        using MC = keel::matfile::MatClass;
        snap.ok = true;
        snap.title = (path.back().kind == InspectStepKind::Child)
            ? path.back().name.clone()
            : keel::format("[{}]", path.back().index + 1u);
        snap.formatBadge = keel::String::from("MAT");

        if (arr->kind == MC::Cell) {
            snap.kind = InspectNodeKind::Container;
            snap.canViewAsContainer = true;
            snap.subtitle = keel::format("{} cell", FormatMatDims(arr->dims.as_ref()).as_ref());
            const keel::usize n = arr->num_cells();
            for (keel::usize i = 0u; i < n; ++i) {
                auto cOpt = arr->cell(i);
                if (!cOpt.has_value()) continue;
                const auto& cArr = cOpt.value();
                InspectChildItem item{};
                item.name = keel::format("{{{}}}", i + 1u);
                item.step.kind = InspectStepKind::Index;
                item.step.index = keel::as<keel::u64>(i);
                item.dtype = MapMatClass(cArr.kind, cArr.is_complex);
                item.kind = (cArr.kind == MC::Struct || cArr.kind == MC::Cell || cArr.kind == MC::Object)
                    ? InspectNodeKind::Container
                    : InspectNodeKind::Tensor;
                item.typeLabel = keel::String::from(InspectDTypeName(item.dtype));
                item.dimsLabel = FormatMatDims(cArr.dims.as_ref());
                item.preview = SummarizeMatArrayPreview(cArr);
                snap.children.push_back(keel::move(item));
            }
            return snap;
        }

        if (arr->kind == MC::Struct || arr->kind == MC::Object) {
            snap.kind = InspectNodeKind::Container;
            snap.canViewAsContainer = true;
            const keel::usize elemCount = arr->numel();
            const auto fnames = arr->field_names();
            snap.subtitle = keel::format(
                "{} {} ({} fields)",
                FormatMatDims(arr->dims.as_ref()).as_ref(),
                arr->kind == MC::Object ? arr->object_class_name() : keel::StringRef("struct"),
                fnames.size()
            );
            if (elemCount <= 1u) {
                for (keel::usize f = 0u; f < fnames.size(); ++f) {
                    auto fOpt = arr->field(0u, f);
                    InspectChildItem item{};
                    item.name = fnames[f].clone();
                    item.step.kind = InspectStepKind::Child;
                    item.step.name = fnames[f].clone();
                    if (fOpt.has_value()) {
                        const auto& fa = fOpt.value();
                        item.dtype = MapMatClass(fa.kind, fa.is_complex);
                        item.kind = (fa.kind == MC::Struct || fa.kind == MC::Cell || fa.kind == MC::Object)
                            ? InspectNodeKind::Container
                            : InspectNodeKind::Tensor;
                        item.typeLabel = keel::String::from(InspectDTypeName(item.dtype));
                        item.dimsLabel = FormatMatDims(fa.dims.as_ref());
                        item.preview = SummarizeMatArrayPreview(fa);
                    }
                    snap.children.push_back(keel::move(item));
                }
            } else {
                const keel::usize cap = elemCount < 512u ? elemCount : 512u;
                for (keel::usize e = 0u; e < cap; ++e) {
                    for (keel::usize f = 0u; f < fnames.size(); ++f) {
                        auto fOpt = arr->field(e, f);
                        if (!fOpt.has_value()) continue;
                        // Flatten element+field or expose single-step? Let's expose fields of elem 0 directly if 1,
                        // otherwise show `(e+1).field` if needed, or struct element index.
                        keel::discard(fOpt);
                    }
                    InspectChildItem item{};
                    item.name = keel::format("({})", e + 1u);
                    item.step.kind = InspectStepKind::Index;
                    item.step.index = keel::as<keel::u64>(e);
                    item.kind = InspectNodeKind::Container;
                    item.dtype = InspectDType::Struct;
                    item.typeLabel = keel::String::from("struct element");
                    item.dimsLabel = keel::String::from("1x1");
                    item.preview = keel::format("{} fields", fnames.size());
                    // Struct array element step handling: handled below when last step is Index on Struct!
                    snap.children.push_back(keel::move(item));
                }
            }
            return snap;
        }

        // Dense numeric / logical / char tensor
        snap.kind = InspectNodeKind::Tensor;
        snap.canViewAsTensor = true;
        snap.tensor.dtype = MapMatClass(arr->kind, arr->is_complex);
        snap.tensor.isComplex = arr->is_complex;
        snap.tensor.readOnly = true;
        for (keel::usize d = 0u; d < arr->dims.size(); ++d) {
            snap.tensor.dims.push_back(keel::as<keel::u64>(arr->dims[d]));
        }
        snap.subtitle = keel::format(
            "{} {}{}",
            FormatDimensionsText(snap.tensor.dims.as_ref()).as_ref(),
            InspectDTypeName(snap.tensor.dtype),
            arr->is_complex ? " (complex)" : ""
        );

        if (arr->is_numeric() && !arr->is_complex) {
            const keel::u64 n = snap.tensor.Numel();
            if (snap.tensor.dims.size() <= 2u && n >= 32u) {
                const keel::u64 r = snap.tensor.dims.size() >= 1u ? snap.tensor.dims[0] : 1u;
                const keel::u64 c = snap.tensor.dims.size() >= 2u ? snap.tensor.dims[1] : 1u;
                const bool colFrames = r >= c;
                const keel::u64 frames = colFrames ? r : c;
                const keel::u32 chs = keel::as<keel::u32>(colFrames ? c : r);
                if (chs >= 1u && chs <= 16u && frames >= 32u) {
                    snap.canViewAsSignal = true;
                    snap.signal.sampleRate = 1000.0;
                    snap.signal.totalFrames = frames;
                    snap.signal.channels = chs;
                    snap.signal.bitsPerSample = keel::as<keel::u32>(keel::matfile::class_element_bytes(arr->kind) * 8u);
                    snap.signal.durationSec = keel::as<keel::f64>(frames) / 1000.0;
                    snap.signal.formatLabel = keel::String::from("MAT Signal");
                }
            }
            if ((snap.tensor.dims.size() == 2u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u) ||
                (snap.tensor.dims.size() == 3u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u &&
                 (snap.tensor.dims[2] == 1u || snap.tensor.dims[2] == 3u || snap.tensor.dims[2] == 4u))) {
                snap.canViewAsImage = true;
                snap.image.height = keel::as<keel::u32>(snap.tensor.dims[0]);
                snap.image.width = keel::as<keel::u32>(snap.tensor.dims[1]);
                snap.image.channels = snap.tensor.dims.size() == 3u ? keel::as<keel::u32>(snap.tensor.dims[2]) : 1u;
                snap.image.pageCount = 1u;
                snap.image.sampleFormat = ImageSampleFormat::Float32;
                snap.image.formatLabel = keel::String::from("MAT Matrix");
            }
        }
        return snap;
    }
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    static keel::String BuildHdf5RelPath(keel::ArrayRef<InspectStep> path) {
        keel::String out{};
        for (keel::usize i = 0u; i < path.size(); ++i) {
            if (i > 0u) out.push_back('/');
            out.append(path[i].name.as_ref());
        }
        return out;
    }

    InspectNodeSnapshot ComputeHdf5NodeLocked(
        LoadedFile& lf,
        keel::StringRef baseName,
        keel::ArrayRef<InspectStep> path
    ) {
        InspectNodeSnapshot snap{};
        const keel::String relPath = BuildHdf5RelPath(path);

        // Try opening as Group (root or subgroup)
        keel::Optional<keel::hdf5::Group> grpOpt{};
        if (path.empty()) {
            grpOpt = lf.h5File.root();
        } else if (auto gRes = lf.h5File.open_group(relPath.as_ref())) {
            grpOpt = keel::move(gRes.value());
        }

        if (grpOpt.has_value() && grpOpt.value().is_valid()) {
            const auto& grp = grpOpt.value();
            snap.ok = true;
            snap.kind = InspectNodeKind::Container;
            snap.title = path.empty() ? keel::String::from(baseName) : path.back().name.clone();
            snap.formatBadge = keel::String::from("HDF5");
            snap.canViewAsContainer = true;

            CollectHdf5Attributes(grp, snap.attributes);
            if (auto linksRes = grp.list_links()) {
                const auto& links = linksRes.value();
                for (keel::usize i = 0u; i < links.size(); ++i) {
                    const auto& lnk = links[i];
                    InspectChildItem item{};
                    item.name = lnk.name.clone();
                    item.step.kind = InspectStepKind::Child;
                    item.step.name = lnk.name.clone();

                    auto oiRes = grp.child_object_info(lnk.name.as_ref());
                    if (oiRes && oiRes.value().type == keel::hdf5::ObjectType::Group) {
                        item.kind = InspectNodeKind::Container;
                        item.dtype = InspectDType::Struct;
                        item.typeLabel = keel::String::from("Group");
                        if (auto subRes = grp.open_group(lnk.name.as_ref())) {
                            if (auto gi = subRes.value().info()) {
                                item.dimsLabel = keel::format("{} items", gi.value().num_links);
                            }
                        }
                    } else if (oiRes && oiRes.value().type == keel::hdf5::ObjectType::Dataset) {
                        item.kind = InspectNodeKind::Tensor;
                        if (auto dsRes = grp.open_dataset(lnk.name.as_ref())) {
                            if (auto dtRes = dsRes.value().datatype()) {
                                item.dtype = MapHdf5Datatype(dtRes.value(), item.typeLabel);
                            }
                            if (auto spRes = dsRes.value().dataspace()) {
                                item.dimsLabel = FormatDimensionsText(spRes.value().dims());
                            }
                            if (auto diRes = dsRes.value().info()) {
                                item.byteSize = diRes.value().allocated_bytes;
                            }
                        }
                    } else {
                        item.kind = InspectNodeKind::Container;
                        item.dtype = InspectDType::Opaque;
                        item.typeLabel = keel::String::from("Datatype/Link");
                        item.canDrill = false;
                    }
                    snap.children.push_back(keel::move(item));
                }
            }
            snap.subtitle = keel::format(
                "{} items, {} attributes",
                snap.children.size(),
                snap.attributes.size()
            );
            return snap;
        }

        // Open as Dataset
        auto dsRes = lf.h5File.open_dataset(relPath.as_ref());
        if (!dsRes) {
            snap.errorMsg = keel::format("HDF5 object '{}' not found", relPath.as_ref());
            return snap;
        }
        const auto& ds = dsRes.value();
        auto dtRes = ds.datatype();
        auto spRes = ds.dataspace();
        if (!dtRes || !spRes) {
            snap.errorMsg = keel::String::from("Failed to read HDF5 dataset header");
            return snap;
        }

        snap.ok = true;
        snap.kind = InspectNodeKind::Tensor;
        snap.title = path.back().name.clone();
        snap.formatBadge = keel::String::from("HDF5");
        snap.canViewAsTensor = true;
        snap.canViewAsContainer = true;
        CollectHdf5Attributes(ds, snap.attributes);

        keel::String dtLabel{};
        snap.tensor.dtype = MapHdf5Datatype(dtRes.value(), dtLabel);
        snap.tensor.readOnly = true;
        const auto dsDims = spRes.value().dims();
        if (dsDims.empty()) {
            snap.tensor.dims.push_back(1u);
        } else {
            for (keel::usize d = 0u; d < dsDims.size(); ++d) {
                snap.tensor.dims.push_back(dsDims[d]);
            }
        }
        snap.subtitle = keel::format(
            "{} {}",
            FormatDimensionsText(snap.tensor.dims.as_ref()).as_ref(),
            dtLabel.as_ref()
        );

        if (dtRes.value().is_numeric()) {
            const keel::u64 n = snap.tensor.Numel();
            if (snap.tensor.dims.size() <= 2u && n >= 32u) {
                const keel::u64 r = snap.tensor.dims[0];
                const keel::u64 c = snap.tensor.dims.size() >= 2u ? snap.tensor.dims[1] : 1u;
                const bool rowFrames = r >= c;
                const keel::u64 frames = rowFrames ? r : c;
                const keel::u32 chs = keel::as<keel::u32>(rowFrames ? c : r);
                if (chs >= 1u && chs <= 16u && frames >= 32u) {
                    snap.canViewAsSignal = true;
                    snap.signal.sampleRate = 1000.0;
                    snap.signal.totalFrames = frames;
                    snap.signal.channels = chs;
                    snap.signal.bitsPerSample = dtRes.value().byte_size * 8u;
                    snap.signal.durationSec = keel::as<keel::f64>(frames) / 1000.0;
                    snap.signal.formatLabel = keel::String::from("HDF5 Signal");
                }
            }
            if ((snap.tensor.dims.size() == 2u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u) ||
                (snap.tensor.dims.size() == 3u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u &&
                 (snap.tensor.dims[2] == 1u || snap.tensor.dims[2] == 3u || snap.tensor.dims[2] == 4u))) {
                snap.canViewAsImage = true;
                snap.image.height = keel::as<keel::u32>(snap.tensor.dims[0]);
                snap.image.width = keel::as<keel::u32>(snap.tensor.dims[1]);
                snap.image.channels = snap.tensor.dims.size() == 3u ? keel::as<keel::u32>(snap.tensor.dims[2]) : 1u;
                snap.image.pageCount = 1u;
                snap.image.sampleFormat = ImageSampleFormat::Float32;
                snap.image.formatLabel = keel::String::from("HDF5 Image");
            }
        }
        return snap;
    }
#endif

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
        LoadedFile& lf = EnsureFileLoadedLocked(rootUri);
        if (!lf.ok) {
            return false;
        }
        if (lf.usesMemStore) {
            bool dummy = false;
            return lf.memStore.QueryTensorTile(rootUri, path, slice, startRow, startCol, rowCount, colCount, outTile, dummy);
        }

        switch (lf.kind) {
            case DetectedFileKind::Mat: {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
                if (path.empty()) return false;
                const auto* topArr = EnsureMatTopVarLocked(lf, path[0].name.as_ref());
                if (!topArr) return false;
                const auto* arr = TraverseMatSubPath(*topArr, path.slice(1u, path.size() - 1u));
                if (!arr) return false;

                keel::Array<keel::u64> dims{};
                for (keel::usize d = 0u; d < arr->dims.size(); ++d) {
                    dims.push_back(keel::as<keel::u64>(arr->dims[d]));
                }
                InspectSliceSpec norm = slice.Clone();
                norm.NormalizeForDims(dims.as_ref());
                const keel::u64 maxRows = norm.rowDim < dims.size() ? dims[norm.rowDim] : 1u;
                const keel::u64 maxCols = dims.size() == 1u
                    ? (norm.colDim == 0u ? dims[0] : 1u)
                    : (norm.colDim < dims.size() ? dims[norm.colDim] : 1u);
                if (startRow >= maxRows || startCol >= maxCols) {
                    outTile = InspectTensorTile{};
                    return true;
                }
                const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
                const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);
                outTile = InspectTensorTile{};
                outTile.startRow = startRow;
                outTile.startCol = startCol;
                outTile.rowCount = rCnt;
                outTile.colCount = cCnt;
                const keel::usize total = keel::as<keel::usize>(rCnt) * cCnt;

                if (arr->kind == keel::matfile::MatClass::Char) {
                    outTile.hasStrings = true;
                    outTile.stringValues.resize(total);
                    const auto u16s = arr->as_utf16();
                    for (keel::u32 r = 0u; r < rCnt; ++r) {
                        for (keel::u32 c = 0u; c < cCnt; ++c) {
                            const keel::u64 rr = (norm.rowDim == 0u) ? (startRow + r) : (startCol + c);
                            const keel::u64 cc = (norm.rowDim == 0u) ? (startCol + c) : (startRow + r);
                            const keel::usize idx = keel::as<keel::usize>(cc * (dims.empty() ? 1u : dims[0]) + rr);
                            if (idx < u16s.size()) {
                                const char ch = (u16s[idx] >= 32u && u16s[idx] < 127u)
                                    ? keel::as<char>(u16s[idx])
                                    : '?';
                                outTile.stringValues[keel::as<keel::usize>(r) * cCnt + c].push_back(ch);
                            }
                        }
                    }
                    return true;
                }

                outTile.isComplex = arr->is_complex;
                outTile.realValues.resize(total);
                if (arr->is_complex) {
                    outTile.imagValues.resize(total);
                }
                for (keel::u32 r = 0u; r < rCnt; ++r) {
                    for (keel::u32 c = 0u; c < cCnt; ++c) {
                        keel::usize linear = 0u;
                        keel::usize stride = 1u;
                        for (keel::usize d = 0u; d < dims.size(); ++d) {
                            keel::u64 coord = 0u;
                            if (d == norm.rowDim) coord = startRow + r;
                            else if (d == norm.colDim) coord = startCol + c;
                            else if (d < norm.fixedIndices.size()) coord = norm.fixedIndices[d];
                            linear += keel::as<keel::usize>(coord) * stride;
                            stride *= keel::as<keel::usize>(dims[d] > 0u ? dims[d] : 1u);
                        }
                        const keel::usize outIdx = keel::as<keel::usize>(r) * cCnt + c;
                        outTile.realValues[outIdx] = ReadMatNumericAt(*arr, linear, false);
                        if (arr->is_complex) {
                            outTile.imagValues[outIdx] = ReadMatNumericAt(*arr, linear, true);
                        }
                    }
                }
                return true;
#else
                break;
#endif
            }
            case DetectedFileKind::Hdf5: {
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
                const keel::String rel = BuildHdf5RelPath(path);
                auto dsRes = lf.h5File.open_dataset(rel.as_ref());
                if (!dsRes) return false;
                auto dtRes = dsRes.value().datatype();
                auto spRes = dsRes.value().dataspace();
                if (!dtRes || !spRes) return false;

                keel::hdf5::Dataspace fileSpace = spRes.value().clone();
                keel::Array<keel::u64> dims{};
                if (fileSpace.dims().empty()) {
                    dims.push_back(1u);
                } else {
                    for (keel::usize d = 0u; d < fileSpace.dims().size(); ++d) {
                        dims.push_back(fileSpace.dims()[d]);
                    }
                }
                InspectSliceSpec norm = slice.Clone();
                norm.NormalizeForDims(dims.as_ref());
                const keel::u64 maxRows = norm.rowDim < dims.size() ? dims[norm.rowDim] : 1u;
                const keel::u64 maxCols = dims.size() == 1u
                    ? (norm.colDim == 0u ? dims[0] : 1u)
                    : (norm.colDim < dims.size() ? dims[norm.colDim] : 1u);
                if (startRow >= maxRows || startCol >= maxCols) {
                    outTile = InspectTensorTile{};
                    return true;
                }
                const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
                const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);

                outTile = InspectTensorTile{};
                outTile.startRow = startRow;
                outTile.startCol = startCol;
                outTile.rowCount = rCnt;
                outTile.colCount = cCnt;
                const keel::usize total = keel::as<keel::usize>(rCnt) * cCnt;

                if (fileSpace.space_class() == keel::hdf5::SpaceClass::Scalar) {
                    if (dtRes.value().is_numeric()) {
                        auto bytesRes = dsRes.value().read_all(keel::hdf5::Datatype::float64());
                        outTile.realValues.resize(1u);
                        if (bytesRes && bytesRes.value().size() >= sizeof(keel::f64)) {
                            outTile.realValues[0] = *reinterpret_cast<const keel::f64*>(bytesRes.value().data());
                        }
                        return true;
                    }
                    if (auto sRes = dsRes.value().read_all_strings()) {
                        outTile.hasStrings = true;
                        outTile.stringValues.resize(1u);
                        if (!sRes.value().empty()) {
                            outTile.stringValues[0] = sRes.value()[0].clone();
                        }
                        return true;
                    }
                    return false;
                }

                // Build N-D hyperslab selection
                const keel::usize rank = fileSpace.rank();
                keel::Array<keel::u64> hsStart{};
                keel::Array<keel::u64> hsStride{};
                keel::Array<keel::u64> hsCount{};
                hsStart.resize(rank);
                hsStride.resize(rank);
                hsCount.resize(rank);
                for (keel::usize d = 0u; d < rank; ++d) {
                    hsStride[d] = 1u;
                    if (d == norm.rowDim) {
                        hsStart[d] = startRow;
                        hsCount[d] = rCnt;
                    } else if (d == norm.colDim) {
                        hsStart[d] = startCol;
                        hsCount[d] = cCnt;
                    } else {
                        hsStart[d] = d < norm.fixedIndices.size() ? norm.fixedIndices[d] : 0u;
                        hsCount[d] = 1u;
                    }
                }
                if (!fileSpace.select_hyperslab(
                        keel::hdf5::SelectOp::Set,
                        hsStart.as_ref(),
                        hsStride.as_ref(),
                        hsCount.as_ref()
                    )) {
                    return false;
                }

                const bool rowBeforeCol = (rank == 1u) || (norm.rowDim < norm.colDim);
                if (dtRes.value().is_numeric()) {
                    const keel::u64 memDims[1] = {keel::as<keel::u64>(total)};
                    auto memSpaceRes = keel::hdf5::Dataspace::simple(keel::ArrayRef<keel::u64>(memDims, 1u));
                    if (!memSpaceRes) return false;
                    keel::Array<keel::f64> rawBuf{};
                    rawBuf.resize(total);
                    keel::MutByteRef rawBytes(
                        reinterpret_cast<keel::u8*>(rawBuf.data()),
                        total * sizeof(keel::f64)
                    );
                    if (!dsRes.value().read(
                            keel::hdf5::Datatype::float64(),
                            memSpaceRes.value(),
                            fileSpace,
                            rawBytes
                        )) {
                        return false;
                    }
                    outTile.realValues.resize(total);
                    if (rowBeforeCol) {
                        outTile.realValues = keel::move(rawBuf);
                    } else {
                        // Hyperslab reads in file row-major order (colDim outer, rowDim inner -> transpose)
                        for (keel::u32 r = 0u; r < rCnt; ++r) {
                            for (keel::u32 c = 0u; c < cCnt; ++c) {
                                outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] =
                                    rawBuf[keel::as<keel::usize>(c) * rCnt + r];
                            }
                        }
                    }
                    return true;
                }

                if (dtRes.value().is_vlen_string() || dtRes.value().is_fixed_string()) {
                    auto strRes = dsRes.value().read_strings(fileSpace);
                    if (!strRes) return false;
                    outTile.hasStrings = true;
                    outTile.stringValues.resize(total);
                    for (keel::u32 r = 0u; r < rCnt; ++r) {
                        for (keel::u32 c = 0u; c < cCnt; ++c) {
                            const keel::usize srcIdx = rowBeforeCol
                                ? (keel::as<keel::usize>(r) * cCnt + c)
                                : (keel::as<keel::usize>(c) * rCnt + r);
                            if (srcIdx < strRes.value().size()) {
                                outTile.stringValues[keel::as<keel::usize>(r) * cCnt + c] =
                                    strRes.value()[srcIdx].clone();
                            }
                        }
                    }
                    return true;
                }
                return false;
#else
                break;
#endif
            }
            case DetectedFileKind::Image:
            case DetectedFileKind::Dicom: {
                // Satisfy View As -> Grid over decoded image/DICOM plane!
                const keel::u32 page = slice.fixedIndices.size() >= 4u
                    ? keel::as<keel::u32>(slice.fixedIndices[3])
                    : (slice.fixedIndices.size() >= 3u &&
                       (lf.kind == DetectedFileKind::Dicom)
                           ? keel::as<keel::u32>(slice.fixedIndices[2])
                           : 0u);
                InspectImagePlane plane{};
                if (!ComputeImagePlaneLocked(rootUri, path, page, plane)) {
                    return false;
                }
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
            case DetectedFileKind::Audio: {
#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
                const keel::u64 totalFrames = lf.audioMeta.totalFrames;
                const keel::u64 totalChs = keel::as<keel::u64>(lf.audioMeta.channels > 0u ? lf.audioMeta.channels : 1u);
                const bool transposed = (slice.rowDim == 1u && slice.colDim == 0u);
                const keel::u64 maxRows = transposed ? totalChs : totalFrames;
                const keel::u64 maxCols = transposed ? totalFrames : totalChs;
                if (startRow >= maxRows || startCol >= maxCols) {
                    outTile = InspectTensorTile{};
                    return true;
                }
                const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
                const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);
                const keel::u64 fStart = transposed ? startCol : startRow;
                const keel::u64 fCount = transposed ? cCnt : rCnt;

                keel::audiofile::AudioDecodeOptions dopts{};
                dopts.start_frame = fStart;
                dopts.end_frame = fStart + fCount;
                dopts.read_metadata = false;
                dopts.layout = keel::audiofile::ChannelLayout::Interleaved;
                auto audRes = !lf.virtualBytes.empty()
                    ? keel::audiofile::decode_audio(lf.virtualBytes.as_ref(), dopts)
                    : keel::audiofile::read_audio(lf.path.as_ref(), dopts);
                if (!audRes) return false;
                const auto& buf = audRes.value();
                const auto src = buf.samples_f64();

                outTile = InspectTensorTile{};
                outTile.startRow = startRow;
                outTile.startCol = startCol;
                outTile.rowCount = rCnt;
                outTile.colCount = cCnt;
                outTile.realValues.resize(keel::as<keel::usize>(rCnt) * cCnt);
                for (keel::u32 r = 0u; r < rCnt; ++r) {
                    for (keel::u32 c = 0u; c < cCnt; ++c) {
                        const keel::u64 fRel = transposed ? keel::as<keel::u64>(c) : keel::as<keel::u64>(r);
                        const keel::u64 chIdx = transposed ? (startRow + r) : (startCol + c);
                        keel::f64 val = 0.0;
                        if (fRel < buf.frames && chIdx < buf.channels) {
                            val = src[keel::as<keel::usize>(fRel) * buf.channels + keel::as<keel::usize>(chIdx)];
                        }
                        outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] = val;
                    }
                }
                return true;
#else
                break;
#endif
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
        LoadedFile& lf = EnsureFileLoadedLocked(rootUri);
        if (!lf.ok) return false;
        if (lf.usesMemStore) {
            bool dummy = false;
            return lf.memStore.QuerySignalWindow(rootUri, path, startFrame, frameCount, outWindow, dummy);
        }

#if defined(GUIKIT_INSPECTOR_HAS_AUDIOFILE)
        if (lf.kind == DetectedFileKind::Audio) {
            const keel::u64 totalFrames = lf.audioMeta.totalFrames;
            if (startFrame >= totalFrames || frameCount == 0u) {
                outWindow = InspectSignalWindow{};
                return true;
            }
            const keel::u64 endFrame = (startFrame + frameCount > totalFrames)
                ? totalFrames
                : (startFrame + frameCount);
            keel::audiofile::AudioDecodeOptions dopts{};
            dopts.start_frame = startFrame;
            dopts.end_frame = endFrame;
            dopts.read_metadata = false;
            dopts.layout = keel::audiofile::ChannelLayout::Planar;
            auto audRes = !lf.virtualBytes.empty()
                ? keel::audiofile::decode_audio(lf.virtualBytes.as_ref(), dopts)
                : keel::audiofile::read_audio(lf.path.as_ref(), dopts);
            if (!audRes) return false;
            const auto& buf = audRes.value();
            const keel::usize nSamples = buf.sample_count();
            outWindow = InspectSignalWindow{};
            outWindow.startFrame = startFrame;
            outWindow.frameCount = keel::as<keel::u32>(buf.frames);
            outWindow.channels = buf.channels;
            outWindow.planarSamples.resize(nSamples);
            if (buf.sample_type == keel::audiofile::SampleFormat::F64) {
                const auto src = buf.samples_f64();
                for (keel::usize i = 0u; i < nSamples; ++i) {
                    outWindow.planarSamples[i] = keel::as<keel::f32>(src[i]);
                }
            } else if (buf.sample_type == keel::audiofile::SampleFormat::F32) {
                const auto src = buf.samples_f32();
                for (keel::usize i = 0u; i < nSamples; ++i) {
                    outWindow.planarSamples[i] = src[i];
                }
            }
            return true;
        }
#endif

        // View As -> Signal on MAT or HDF5 1D/2D numeric array via tile fetch
        const InspectNodeSnapshot snap = ComputeNodeLocked(rootUri, path);
        if (!snap.ok || !snap.canViewAsSignal) return false;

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
        LoadedFile& lf = EnsureFileLoadedLocked(rootUri);
        if (!lf.ok) return false;
        if (lf.usesMemStore) {
            bool dummy = false;
            return lf.memStore.QueryImagePlane(rootUri, path, pageIndex, outPlane, dummy);
        }

        switch (lf.kind) {
            case DetectedFileKind::Image: {
#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
                keel::imagefile::ImageDecodeOptions opts{};
                opts.page = pageIndex < lf.imgInfo.page_count ? pageIndex : 0u;
                opts.expand_indexed = true;
                opts.apply_exif_orientation = true;
                auto imgRes = !lf.virtualBytes.empty()
                    ? keel::imagefile::decode_image(lf.virtualBytes.as_ref(), opts)
                    : keel::imagefile::read_image(lf.path.as_ref(), opts);
                if (!imgRes) return false;
                auto img = keel::move(imgRes.value());
                if (img.channels == 2u) {
                    // ImageView expects 1, 3, or 4 channels; convert Grey+Alpha to RGBA8.
                    auto rgbaRes = keel::imagefile::convert_to_rgba8(img.view());
                    if (!rgbaRes) return false;
                    img = keel::move(rgbaRes.value());
                }

                outPlane = InspectImagePlane{};
                outPlane.pageIndex = opts.page;
                outPlane.width = img.width;
                outPlane.height = img.height;
                outPlane.channels = img.channels;
                outPlane.generation = (generation << 16u) ^ keel::as<keel::u64>(opts.page + 1u);

                const keel::usize sampleTotal = keel::as<keel::usize>(img.width) * img.height * img.channels;
                using ST = keel::imagefile::SampleType;
                if (img.sample_type == ST::U8) {
                    outPlane.sampleFormat = ImageSampleFormat::UInt8;
                    outPlane.u8Pixels = keel::move(img.pixels);
                    outPlane.dataMin = 0.0f;
                    outPlane.dataMax = 255.0f;
                } else if (img.sample_type == ST::U16) {
                    outPlane.sampleFormat = ImageSampleFormat::UInt16;
                    outPlane.u16Pixels.resize(sampleTotal);
                    const auto* src = reinterpret_cast<const keel::u16*>(img.pixels.data());
                    keel::u16 lo = 65535u;
                    keel::u16 hi = 0u;
                    for (keel::usize i = 0u; i < sampleTotal; ++i) {
                        outPlane.u16Pixels[i] = src[i];
                        if (src[i] < lo) lo = src[i];
                        if (src[i] > hi) hi = src[i];
                    }
                    outPlane.dataMin = keel::as<keel::f32>(lo);
                    outPlane.dataMax = keel::as<keel::f32>(hi);
                } else {
                    outPlane.sampleFormat = ImageSampleFormat::Float32;
                    outPlane.f32Pixels.resize(sampleTotal);
                    keel::f32 lo = 1.0e30f;
                    keel::f32 hi = -1.0e30f;
                    for (keel::usize i = 0u; i < sampleTotal; ++i) {
                        keel::f32 v = 0.0f;
                        if (img.sample_type == ST::F32) {
                            v = reinterpret_cast<const keel::f32*>(img.pixels.data())[i];
                        } else if (img.sample_type == ST::F64) {
                            v = keel::as<keel::f32>(reinterpret_cast<const keel::f64*>(img.pixels.data())[i]);
                        } else if (img.sample_type == ST::I16) {
                            v = keel::as<keel::f32>(reinterpret_cast<const keel::i16*>(img.pixels.data())[i]);
                        } else if (img.sample_type == ST::U32) {
                            v = keel::as<keel::f32>(reinterpret_cast<const keel::u32*>(img.pixels.data())[i]);
                        } else if (img.sample_type == ST::I32) {
                            v = keel::as<keel::f32>(reinterpret_cast<const keel::i32*>(img.pixels.data())[i]);
                        } else if (img.sample_type == ST::I8) {
                            v = keel::as<keel::f32>(reinterpret_cast<const keel::i8*>(img.pixels.data())[i]);
                        }
                        outPlane.f32Pixels[i] = v;
                        if (v < lo) lo = v;
                        if (v > hi) hi = v;
                    }
                    outPlane.dataMin = sampleTotal > 0u ? lo : 0.0f;
                    outPlane.dataMax = sampleTotal > 0u ? hi : 1.0f;
                }
                return true;
#else
                break;
#endif
            }
            case DetectedFileKind::Dicom: {
#if defined(GUIKIT_INSPECTOR_HAS_DICOM)
                if (!EnsureDicomPixelsLocked(lf)) {
                    return false;
                }
                const auto& pb = lf.dicomPixels;
                const keel::u32 slice = pageIndex < pb.frames ? pageIndex : 0u;
                const keel::u32 outCh = (pb.samples_per_pixel == 3u || pb.samples_per_pixel == 4u)
                    ? pb.samples_per_pixel
                    : 1u;
                const keel::usize frameSamples = keel::as<keel::usize>(pb.rows) * pb.cols * outCh;
                const keel::usize srcFrameStride = keel::as<keel::usize>(pb.rows) * pb.cols * pb.samples_per_pixel;
                const keel::usize srcBase = keel::as<keel::usize>(slice) * srcFrameStride;

                outPlane = InspectImagePlane{};
                outPlane.pageIndex = slice;
                outPlane.width = pb.cols;
                outPlane.height = pb.rows;
                outPlane.channels = outCh;
                outPlane.sampleFormat = ImageSampleFormat::Float32;
                outPlane.generation = (generation << 16u) ^ keel::as<keel::u64>(slice + 1u);
                outPlane.f32Pixels.resize(frameSamples);

                const keel::f64 slope = lf.dicomMeta.hasRescale ? lf.dicomMeta.rescaleSlope : 1.0;
                const keel::f64 intercept = lf.dicomMeta.hasRescale ? lf.dicomMeta.rescaleIntercept : 0.0;
                const bool invertMonochrome1 = (lf.dicomMeta.colorSpaceLabel.as_ref().trim() == "MONOCHROME1");

                keel::f32 lo = 1.0e30f;
                keel::f32 hi = -1.0e30f;
                using SF = keel::dicom::SampleFormat;
                for (keel::usize i = 0u; i < frameSamples; ++i) {
                    const keel::usize sIdx = srcBase + i;
                    keel::f64 raw = 0.0;
                    switch (pb.sample_format) {
                        case SF::U8:  raw = keel::as<keel::f64>(pb.data[sIdx]); break;
                        case SF::I8:  raw = keel::as<keel::f64>(reinterpret_cast<const keel::i8*>(pb.data.data())[sIdx]); break;
                        case SF::U16: raw = keel::as<keel::f64>(reinterpret_cast<const keel::u16*>(pb.data.data())[sIdx]); break;
                        case SF::I16: raw = keel::as<keel::f64>(reinterpret_cast<const keel::i16*>(pb.data.data())[sIdx]); break;
                        case SF::U32: raw = keel::as<keel::f64>(reinterpret_cast<const keel::u32*>(pb.data.data())[sIdx]); break;
                        case SF::I32: raw = keel::as<keel::f64>(reinterpret_cast<const keel::i32*>(pb.data.data())[sIdx]); break;
                    }
                    const keel::f32 val = keel::as<keel::f32>(raw * slope + intercept);
                    outPlane.f32Pixels[i] = val;
                    if (val < lo) lo = val;
                    if (val > hi) hi = val;
                }
                if (invertMonochrome1 && outCh == 1u && frameSamples > 0u) {
                    for (keel::usize i = 0u; i < frameSamples; ++i) {
                        outPlane.f32Pixels[i] = hi - (outPlane.f32Pixels[i] - lo);
                    }
                }
                outPlane.dataMin = frameSamples > 0u ? lo : 0.0f;
                outPlane.dataMax = frameSamples > 0u ? hi : 1.0f;
                return true;
#else
                break;
#endif
            }
            case DetectedFileKind::Mat:
            case DetectedFileKind::Hdf5: {
                // View As -> Image over 2D/3D numeric MAT or HDF5 array
                const InspectNodeSnapshot snap = ComputeNodeLocked(rootUri, path);
                if (!snap.ok || !snap.canViewAsImage) return false;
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
            default:
                break;
        }
        return false;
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

bool FileInspectSource::CanInspectFile(keel::StringRef path, keel::ByteRef magicPrefix) noexcept {
    return DetectByMagicAndExt(path, magicPrefix) != DetectedFileKind::Unknown;
}

void FileInspectSource::SetVirtualFileReader(VirtualFileReader reader) {
    keel::LockGuard lock(m_impl->mutex);
    m_impl->virtualReader = keel::move(reader);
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
    m_impl->files.clear();
    m_impl->nodeCache.clear();
    m_impl->tileCache.clear();
    m_impl->statsCache.clear();
    m_impl->windowCache.clear();
    m_impl->planeCache.clear();
    ++m_impl->generation;
}

void FileInspectSource::InvalidateFile(keel::StringRef path) {
    keel::LockGuard lock(m_impl->mutex);
    for (keel::usize i = 0u; i < m_impl->files.size(); ++i) {
        if (m_impl->files[i]->path.as_ref() == path) {
            m_impl->files.erase(i);
            break;
        }
    }
    m_impl->nodeCache.clear();
    m_impl->tileCache.clear();
    m_impl->statsCache.clear();
    m_impl->windowCache.clear();
    m_impl->planeCache.clear();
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

} // namespace guikit::inspector
