#pragma once

#include "guikit/inspector/inspect_types.hpp"
#include "guikit/plot/figure_document.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/encoding.h"
#include "keel/filetype.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/result.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Deep-clones a `guikit::plot::FigureDocument` (including all axes, series, baselines, and annotations).
[[nodiscard]] guikit::plot::FigureDocument CloneFigureDocument(const guikit::plot::FigureDocument& src);

/// Format- and transport-agnostic data provider consumed by all `guikit::inspector` widgets.
/// Implementations never block the UI render loop: async providers populate `outPending = true`
/// while background I/O or IPC fetches are in flight, invoke the registered wake callback on
/// worker completion, and return `true` from `Pump()` when results are ready on the UI thread.
class IInspectSource {
public:
    virtual ~IInspectSource() = default;

    /// Registers an optional thread-safe wake callback (e.g. `MainWindow::WakeUp`) invoked when async jobs complete.
    virtual void SetWakeCallback(keel::Function<void()> onWake) {
        keel::discard(onWake);
    }

    /// Switches between non-blocking background loading and immediate synchronous execution (no-op for purely synchronous sources).
    virtual void SetAsyncEnabled(bool enabled) {
        keel::discard(enabled);
    }
    [[nodiscard]] virtual bool IsAsyncEnabled() const noexcept { return false; }

    /// Drains any completed async results onto the UI thread. Returns true when new data arrived.
    virtual bool Pump() noexcept { return false; }

    /// Monotonic revision counter bumped whenever underlying data mutates or finishes loading.
    [[nodiscard]] virtual keel::u64 Generation() const noexcept = 0;

    /// Queries node metadata, children, and attributes for `(rootUri, path)`.
    virtual bool QueryNode(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        InspectNodeSnapshot& outSnapshot,
        bool& outPending
    ) = 0;

    /// Queries a 2D tile `[startRow .. startRow+rowCount) x [startCol .. startCol+colCount)` of a tensor/table.
    virtual bool QueryTensorTile(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        InspectTensorTile& outTile,
        bool& outPending
    ) = 0;

    /// Queries summary statistics (`min`, `max`, `mean`, `std`, `NaN`) for the active 2D tensor slice.
    virtual bool QueryTensorStats(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        InspectTensorStats& outStats,
        bool& outPending
    ) = 0;

    /// Queries a decoded planar `f32` audio/signal window `[startFrame .. startFrame+frameCount)`.
    virtual bool QuerySignalWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 startFrame,
        keel::u32 frameCount,
        InspectSignalWindow& outWindow,
        bool& outPending
    ) = 0;

    /// Queries a decoded 2D image page or calibrated DICOM slice `pageIndex`.
    virtual bool QueryImagePlane(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u32 pageIndex,
        InspectImagePlane& outPlane,
        bool& outPending
    ) = 0;

    /// Queries one or more decoded `guikit::plot::FigureDocument`s for `FigureInspector` (`.fig` or live figures).
    virtual bool QueryFigureDocument(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::Array<guikit::plot::FigureDocument>& outFigures,
        bool& outPending
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        outFigures.clear();
        outPending = false;
        return false;
    }

    /// Queries decoded UTF-8 text (full document or read-only window `[windowOffset .. windowOffset+maxBytes)`).
    virtual bool QueryTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 windowOffset,
        keel::u32 maxBytes,
        InspectTextPayload& outText,
        bool& outPending
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        keel::discard(windowOffset);
        keel::discard(maxBytes);
        outText = InspectTextPayload{};
        outPending = false;
        return false;
    }

    /// Commits edited UTF-8 text back to the underlying file or in-memory target, preserving `encoding` and `eol`.
    virtual bool CommitTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef utf8Text,
        keel::TextEncoding encoding,
        keel::EolKind eol,
        keel::String& outError
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        keel::discard(utf8Text);
        keel::discard(encoding);
        keel::discard(eol);
        outError = keel::String::from("Target is read-only");
        return false;
    }

    /// Queries a virtualized raw byte window `[offset .. offset+length)` for `HexInspector`.
    virtual bool QueryByteWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 offset,
        keel::u32 length,
        InspectByteWindow& outWindow,
        bool& outPending
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        keel::discard(offset);
        keel::discard(length);
        outWindow = InspectByteWindow{};
        outPending = false;
        return false;
    }

    /// Optional cell mutation hook for writable tensor/table sources.
    virtual bool CommitTensorCell(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 row,
        keel::u64 col,
        keel::StringRef newValueText,
        keel::String& outError
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        keel::discard(slice);
        keel::discard(row);
        keel::discard(col);
        keel::discard(newValueText);
        outError = keel::String::from("Target is read-only");
        return false;
    }

    /// Returns true if `(rootUri, path)` represents an archive, archive folder, or archive file entry
    /// that can be extracted to the host filesystem.
    [[nodiscard]] virtual bool CanExtractToDisk(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        bool& outIsDirectory,
        keel::String& outSuggestedName
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        outIsDirectory = false;
        outSuggestedName.clear();
        return false;
    }

    /// Extracts an archive, virtual archive directory, or single archive file entry to `destDiskPath`
    /// (`destDiskPath` is a target directory when `outIsDirectory == true`, or a target file path otherwise).
    virtual bool ExtractToDisk(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef destDiskPath,
        keel::String& outError
    ) {
        keel::discard(rootUri);
        keel::discard(path);
        keel::discard(destDiskPath);
        outError = keel::String::from("Extraction is not supported by this source");
        return false;
    }
};

/// Zero-I/O in-memory data source for `guikit_showroom`, unit tests, and embedded synthetic buffers.
class InMemoryInspectSource final : public IInspectSource {
public:
    InMemoryInspectSource();
    ~InMemoryInspectSource() noexcept override;

    InMemoryInspectSource(const InMemoryInspectSource&) = delete;
    InMemoryInspectSource& operator=(const InMemoryInspectSource&) = delete;

    void Clear() noexcept;
    void BumpGeneration() noexcept;

    /// Registers a container node at `(rootUri, path)` with children and optional attributes.
    void PutContainer(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::StringRef formatBadge,
        keel::ArrayRef<InspectChildItem> children,
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a column-major `f64` N-D tensor at `(rootUri, path)`.
    void PutTensorF64(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::ArrayRef<keel::u64> dims,
        keel::ArrayRef<keel::f64> colMajorValues,
        bool writable = false,
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a named-column table (`cols` columns x `rows` rows of formatted strings).
    void PutTable(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::ArrayRef<InspectTableColumn> columns,
        keel::u64 rowCount,
        keel::ArrayRef<keel::String> rowMajorCells,
        keel::ArrayRef<InspectAttribute> attributes = {},
        bool writable = false
    );

    /// Registers a planar `f32` multi-channel signal `[ch * totalFrames + frame]`.
    void PutSignalF32(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::f64 sampleRate,
        keel::u32 channels,
        keel::u64 totalFrames,
        keel::ArrayRef<keel::f32> planarSamples,
        keel::StringRef formatBadge = "SIGNAL",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers an 8-bit interleaved RGB/RGBA/Mono image (1 or more pages).
    void PutImageU8(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::u32 width,
        keel::u32 height,
        keel::u32 channels,
        keel::u32 pageCount,
        keel::ArrayRef<keel::u8> allPagesPixels,
        keel::StringRef formatBadge = "IMAGE",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a calibrated `f32` 3D DICOM series (`sliceCount` frames of `width x height` in `HU`) + DICOM tags.
    void PutDicomVolumeF32(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectImageMeta& meta,
        keel::ArrayRef<keel::f32> allSlicesHu,
        keel::ArrayRef<InspectAttribute> dicomTags
    );

    /// Registers a scientific `FigureDocument` (or multi-figure list) for `FigureInspector`.
    void PutFigure(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        const guikit::plot::FigureDocument& figure,
        keel::StringRef formatBadge = "FIG",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );
    void PutFigures(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::ArrayRef<guikit::plot::FigureDocument> figures,
        keel::StringRef formatBadge = "FIG",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a plain-text or source-code document for `TextInspector` (and `HexInspector`).
    void PutText(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::StringRef utf8Text,
        bool writable = true,
        keel::StringRef languageHint = {},
        keel::StringRef formatBadge = "TEXT",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a Markdown document for `MarkdownInspector`, `TextInspector`, and `HexInspector`.
    void PutMarkdown(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::StringRef utf8Markdown,
        bool writable = true,
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Registers a raw binary buffer for `HexInspector`.
    void PutBytes(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::ByteRef rawBytes,
        keel::StringRef formatBadge = "BIN",
        keel::ArrayRef<InspectAttribute> attributes = {}
    );

    /// Reads back the latest committed UTF-8 text stored at `(rootUri, path)` (empty if none).
    [[nodiscard]] keel::String GetStoredText(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path = {}
    ) const;

    [[nodiscard]] keel::u64 Generation() const noexcept override;
    bool QueryNode(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        InspectNodeSnapshot& outSnapshot,
        bool& outPending
    ) override;
    bool QueryTensorTile(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        InspectTensorTile& outTile,
        bool& outPending
    ) override;
    bool QueryTensorStats(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        InspectTensorStats& outStats,
        bool& outPending
    ) override;
    bool QuerySignalWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 startFrame,
        keel::u32 frameCount,
        InspectSignalWindow& outWindow,
        bool& outPending
    ) override;
    bool QueryImagePlane(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u32 pageIndex,
        InspectImagePlane& outPlane,
        bool& outPending
    ) override;
    bool QueryFigureDocument(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::Array<guikit::plot::FigureDocument>& outFigures,
        bool& outPending
    ) override;
    bool QueryTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 windowOffset,
        keel::u32 maxBytes,
        InspectTextPayload& outText,
        bool& outPending
    ) override;
    bool CommitTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef utf8Text,
        keel::TextEncoding encoding,
        keel::EolKind eol,
        keel::String& outError
    ) override;
    bool QueryByteWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 offset,
        keel::u32 length,
        InspectByteWindow& outWindow,
        bool& outPending
    ) override;
    bool CommitTensorCell(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 row,
        keel::u64 col,
        keel::StringRef newValueText,
        keel::String& outError
    ) override;

private:
    struct Impl;
    keel::UniquePtr<Impl> m_impl{};
};

/// Direct `keelcpp`-backed universal file inspection source supporting:
/// - Scientific & engineering containers: `.fig`, `.mat` (v4/v6/v7/v7.3), `.h5`/`.hdf5`/`.nde`
/// - Multi-file archives with recursive in-memory drill-in: `.zip`, `.tar`, `.tar.gz`/`.tgz`, `.tar.lz4`, `.tar.xz`/`.txz`, `.7z`
/// - Structured documents & tables: `.json`, `.xml`, `.csv`, `.tsv`, `.xls`, `.xlsx`
/// - Media & medical imaging: `.wav`, `.flac`, `.mp3`, `.aiff`, `.caf`, `.png`, `.jpg`, `.webp`, `.tiff`, `.bmp`, `.gif`, `.dcm` (DICOM)
/// - Markdown, source code, plain text (UTF-8/UTF-16/CP1251/Latin-1 with atomic save), and universal Hex binary fallback.
class FileInspectSource final : public IInspectSource {
public:
    using VirtualFileReader = keel::Function<keel::Result<keel::Array<keel::u8>>(keel::StringRef path)>;

    explicit FileInspectSource(bool asyncWorker = true);
    ~FileInspectSource() noexcept override;

    FileInspectSource(const FileInspectSource&) = delete;
    FileInspectSource& operator=(const FileInspectSource&) = delete;

    /// Classifies `path` and optional `magicPrefix` via `keel::sniff_file_type` (`FileCategory`, `FileFormat`, MIME, text flag).
    [[nodiscard]] static keel::FileTypeInfo ClassifyFile(
        keel::StringRef path,
        keel::ByteRef magicPrefix = {}
    ) noexcept;

    /// Returns true when `path` is a rich data/archive/media/document file suitable for default double-click
    /// inspection in `Commander` or `NumKit` (explicitly excluding `.exe`/`.dll` executables and `.m`/`.cpp` scripts).
    [[nodiscard]] static bool IsRichInspectableFile(
        keel::StringRef path,
        keel::ByteRef magicPrefix = {}
    ) noexcept;

    /// Alias for `IsRichInspectableFile` preserving double-click routing safety for hosts distinguishing data files from apps/scripts.
    [[nodiscard]] static bool CanInspectFile(
        keel::StringRef path,
        keel::ByteRef magicPrefix = {}
    ) noexcept {
        return IsRichInspectableFile(path, magicPrefix);
    }

    /// Optional custom byte-reader hook for virtual/sandboxed filesystems when path is not directly on host disk.
    void SetVirtualFileReader(VirtualFileReader reader);

    /// Switches between non-blocking background `keel::Thread` loading and immediate synchronous execution.
    void SetAsyncEnabled(bool enabled) override;
    [[nodiscard]] bool IsAsyncEnabled() const noexcept override;

    /// Drops cached file handles and decoded tiles/planes/archives (e.g. on manual refresh).
    void InvalidateAll();
    void InvalidateFile(keel::StringRef path);

    void SetWakeCallback(keel::Function<void()> onWake) override;
    bool Pump() noexcept override;
    [[nodiscard]] keel::u64 Generation() const noexcept override;

    bool QueryNode(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        InspectNodeSnapshot& outSnapshot,
        bool& outPending
    ) override;
    bool QueryTensorTile(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        keel::u64 startRow,
        keel::u64 startCol,
        keel::u32 rowCount,
        keel::u32 colCount,
        InspectTensorTile& outTile,
        bool& outPending
    ) override;
    bool QueryTensorStats(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectSliceSpec& slice,
        InspectTensorStats& outStats,
        bool& outPending
    ) override;
    bool QuerySignalWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 startFrame,
        keel::u32 frameCount,
        InspectSignalWindow& outWindow,
        bool& outPending
    ) override;
    bool QueryImagePlane(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u32 pageIndex,
        InspectImagePlane& outPlane,
        bool& outPending
    ) override;
    bool QueryFigureDocument(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::Array<guikit::plot::FigureDocument>& outFigures,
        bool& outPending
    ) override;
    bool QueryTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 windowOffset,
        keel::u32 maxBytes,
        InspectTextPayload& outText,
        bool& outPending
    ) override;
    bool CommitTextData(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef utf8Text,
        keel::TextEncoding encoding,
        keel::EolKind eol,
        keel::String& outError
    ) override;
    bool QueryByteWindow(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 offset,
        keel::u32 length,
        InspectByteWindow& outWindow,
        bool& outPending
    ) override;
    [[nodiscard]] bool CanExtractToDisk(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        bool& outIsDirectory,
        keel::String& outSuggestedName
    ) override;
    bool ExtractToDisk(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef destDiskPath,
        keel::String& outError
    ) override;

private:
    struct Impl;
    keel::UniquePtr<Impl> m_impl{};
};

} // namespace guikit::inspector
