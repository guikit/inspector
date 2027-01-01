#pragma once

#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/plot/figure_document.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/encoding.h"
#include "keel/filetype.h"
#include "keel/fs.h"
#include "keel/hash_map.h"
#include "keel/json.h"
#include "keel/ref.h"
#include "keel/string.h"
#include "keel/sync.h"

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
#include "keel/archive.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
#include "keel/figfile.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
#include "keel/matfile.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
#include "keel/hdf5/file.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_XML)
#include "keel/xml.h"
#endif

#if defined(GUIKIT_INSPECTOR_HAS_IMAGEFILE)
#include "keel/imagefile.h"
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

namespace guikit::inspector::detail {

/// Concrete format handler chosen for a `LoadedTarget` (disk file or extracted archive entry).
enum class DetectedFormat : keel::u8 {
    Binary = 0u,
    Archive,
    Fig,
    Mat,
    Hdf5,
    Json,
    Xml,
    Csv,
    Xls,
    Audio,
    Image,
    Dicom,
    Markdown,
    Text
};

/// Maximum file size loaded eagerly into `guikit::TextDocument` or structured JSON/XML DOM
/// before switching to read-only 256 KiB streaming windows.
inline constexpr keel::u64 kMaxEditableTextBytes = 32ULL * 1024ULL * 1024ULL;
inline constexpr keel::u64 kMaxStructuredDomBytes = 32ULL * 1024ULL * 1024ULL;

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
struct ArchiveDirNode {
    keel::String path{};
    keel::String name{};
    keel::Array<keel::u32> subDirs{};
    keel::Array<keel::usize> files{};
    keel::u64 recursiveFileCount = 0u;
    keel::u64 recursiveUncompressedBytes = 0u;
};

struct ArchiveTreeIndex {
    keel::Array<ArchiveDirNode> dirs{};
    keel::HashMap<keel::String, keel::u32> dirPathToNode{};
    keel::HashMap<keel::String, keel::usize> filePathToEntry{};
    keel::u64 totalFileCount = 0u;
    keel::u64 totalUncompressedBytes = 0u;
    keel::u64 totalCompressedBytes = 0u;
};
#endif

/// Unified byte-backed inspection target representing either a top-level file on disk
/// or an in-memory buffer extracted from a parent `.zip` / `.tar*` / `.7z` archive.
struct LoadedTarget {
    mutable keel::Mutex ioMutex{}; ///< Per-target I/O lock (never blocks global UI cache lookups!)
    keel::String cacheKey{};
    keel::String diskPath{};    ///< Non-empty only when backed directly by host filesystem
    keel::String displayName{}; ///< Leaf filename (e.g. "report.md" or "experiment.fig")
    bool isDiskFile = false;
    keel::u64 totalByteSize = 0u;
    keel::FileTypeInfo typeInfo{};
    DetectedFormat kind = DetectedFormat::Binary;
    bool ok = false;
    bool domSkippedLargeFile = false;
    bool preferTextDefaultKind = false;
    keel::Array<InspectAttribute> inheritedAttrs{};
    keel::String errorMsg{};

    /// Owned raw bytes when extracted from an archive, read via `VirtualFileReader`, or cached for DOM formats.
    keel::Array<keel::u8> inMemoryBytes{};
    bool hasFullBytesInMemory = false;

    /// Pre-populated fast store used by tabular CSV/XLS adapters.
    InMemoryInspectSource memStore{};
    bool usesMemStore = false;

    /// Cached text encoding & line-count summary for Text / Markdown / JSON / XML / CSV targets.
    keel::TextEncodingInfo textEnc{};
    keel::u64 textLineCount = 0u;

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    keel::archive::ArchiveReader archiveReader{};
    ArchiveTreeIndex archiveIndex{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
    keel::Array<guikit::plot::FigureDocument> figDocs{};
    InspectFigureMeta figMeta{};
#endif

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    keel::matfile::MatToc matToc{};
    struct CachedMatVar {
        keel::String name{};
        keel::matfile::MatArray array{};
    };
    keel::Array<CachedMatVar> matVars{};
    bool hasMatToc = false;
#endif

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    keel::hdf5::File h5File{};
#endif

    keel::json::Value jsonRoot{};
    bool jsonParsed = false;

#if defined(GUIKIT_INSPECTOR_HAS_XML)
    keel::xml::Node xmlRoot{};
    bool xmlParsed = false;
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

// --- Shared Utility Helpers (`file_inspect_source.cpp` / `format_hex.cpp`) ---
[[nodiscard]] char AsciiLower(char c) noexcept;
[[nodiscard]] keel::String LowerExtension(keel::StringRef path);
[[nodiscard]] keel::String UpperBadge(keel::StringRef s);
[[nodiscard]] keel::String BuildSingleLineTextPreview(keel::StringRef utf8, keel::usize maxBytes = 80u);
void PushAttr(
    keel::Array<InspectAttribute>& attrs,
    keel::StringRef key,
    keel::StringRef value,
    keel::StringRef vr = {},
    keel::StringRef tag = {}
);

[[nodiscard]] DetectedFormat DetectTargetFormat(
    keel::StringRef pathOrName,
    keel::ByteRef magicPrefix,
    keel::FileTypeInfo& outTypeInfo
) noexcept;

bool EnsureAllTargetBytes(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader
);

// --- Format Adapters ---

// format_hex.cpp
bool OpenBinaryTarget(LoadedTarget& target);
[[nodiscard]] InspectNodeSnapshot ComputeBinaryNode(const LoadedTarget& target);
bool QueryTargetByteWindow(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::u64 offset,
    keel::u32 length,
    InspectByteWindow& outWindow
);

// format_archive.cpp
bool OpenArchiveTarget(LoadedTarget& target);
bool MatchArchiveFileEntryPrefix(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::usize& outEntryIndex,
    keel::String& outEntryPath
);
[[nodiscard]] bool HasArchiveDirectoryPrefix(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
[[nodiscard]] InspectNodeSnapshot ComputeArchiveNode(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
bool ExtractArchiveSubtreeToDir(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::StringRef destDir,
    keel::String& outError
);

// format_fig.cpp
bool OpenFigTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);
[[nodiscard]] InspectNodeSnapshot ComputeFigNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
bool QueryTargetFigures(
    const LoadedTarget& target,
    keel::Array<guikit::plot::FigureDocument>& outFigures
);

// format_mat.cpp
bool OpenMatTarget(LoadedTarget& target);
bool MatchMatScalarStringPrefix(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::String& outDisplayName,
    keel::String& outUtf8
);
[[nodiscard]] InspectNodeSnapshot ComputeMatNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
bool ComputeMatTensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
);

// format_hdf5.cpp
bool OpenHdf5Target(LoadedTarget& target);
bool MatchHdf5ScalarStringPrefix(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::String& outDisplayName,
    keel::String& outUtf8,
    keel::Array<InspectAttribute>& outAttrs
);
[[nodiscard]] InspectNodeSnapshot ComputeHdf5Node(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
bool ComputeHdf5TensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
);

// format_json_xml.cpp
bool OpenJsonTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);
[[nodiscard]] InspectNodeSnapshot ComputeJsonNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);
bool ComputeJsonTensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
);

bool OpenXmlTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);
[[nodiscard]] InspectNodeSnapshot ComputeXmlNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
);

// format_table.cpp
bool OpenCsvTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);
bool OpenXlsTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);

// format_media_dicom.cpp
bool OpenAudioTarget(LoadedTarget& target);
[[nodiscard]] InspectNodeSnapshot ComputeAudioNode(const LoadedTarget& target);
bool ComputeAudioTensorTile(
    LoadedTarget& target,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
);
bool ComputeAudioSignalWindow(
    LoadedTarget& target,
    keel::u64 startFrame,
    keel::u32 frameCount,
    InspectSignalWindow& outWindow
);

bool OpenImageTarget(LoadedTarget& target);
[[nodiscard]] InspectNodeSnapshot ComputeImageNode(const LoadedTarget& target);
bool ComputeRasterImagePlane(
    LoadedTarget& target,
    keel::u32 pageIndex,
    keel::u64 generation,
    InspectImagePlane& outPlane
);

bool OpenDicomTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader);
[[nodiscard]] InspectNodeSnapshot ComputeDicomNode(const LoadedTarget& target);
bool ComputeDicomImagePlane(
    LoadedTarget& target,
    keel::u32 pageIndex,
    keel::u64 generation,
    InspectImagePlane& outPlane
);

// format_text.cpp
bool OpenTextOrMarkdownTarget(
    LoadedTarget& target,
    bool isMarkdown,
    const FileInspectSource::VirtualFileReader& virtualReader
);
[[nodiscard]] InspectNodeSnapshot ComputeTextOrMarkdownNode(
    const LoadedTarget& target,
    bool isMarkdown
);
bool QueryTargetTextData(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::u64 windowOffset,
    keel::u32 maxBytes,
    InspectTextPayload& outPayload
);
bool CommitTargetTextData(
    LoadedTarget& target,
    keel::StringRef utf8Text,
    keel::TextEncoding encoding,
    keel::EolKind eol,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::String& outError
);

} // namespace guikit::inspector::detail
