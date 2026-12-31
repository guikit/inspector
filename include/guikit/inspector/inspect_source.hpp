#pragma once

#include "guikit/inspector/inspect_types.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/function.h"
#include "keel/ref.h"
#include "keel/result.h"
#include "keel/smart_ptr.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Format- and transport-agnostic data provider consumed by all `guikit::inspector` widgets.
/// Implementations never block the UI render loop: async providers populate `outPending = true`
/// while background I/O or IPC fetches are in flight, and return `true` from `Pump()` when ready.
class IInspectSource {
public:
    virtual ~IInspectSource() = default;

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

    /// Optional cell mutation hook for writable sources (e.g. live workspace tensors).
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

    /// Registers a named-column table (`cols` columns x `rows` rows of formatted strings / optional numbers).
    void PutTable(
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::StringRef title,
        keel::ArrayRef<InspectTableColumn> columns,
        keel::u64 rowCount,
        keel::ArrayRef<keel::String> rowMajorCells,
        keel::ArrayRef<InspectAttribute> attributes = {}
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

/// Direct `keelcpp`-backed file inspection source supporting `.mat`, `.h5`/`.hdf5`/`.nde`,
/// `.wav`/`.flac`/`.mp3`/`.aiff`/`.caf`, `.png`/`.jpg`/`.webp`/`.tiff`/`.bmp`/`.gif`, `.dcm` (DICOM),
/// and `.csv`/`.tsv`/`.xls`/`.xlsx`, with non-blocking background worker loading and LRU caching.
class FileInspectSource final : public IInspectSource {
public:
    using VirtualFileReader = keel::Function<keel::Result<keel::Array<keel::u8>>(keel::StringRef path)>;

    explicit FileInspectSource(bool asyncWorker = true);
    ~FileInspectSource() noexcept override;

    FileInspectSource(const FileInspectSource&) = delete;
    FileInspectSource& operator=(const FileInspectSource&) = delete;

    /// Returns true if `path` (or optional 256-byte `magicPrefix`) matches a supported inspectable file format.
    [[nodiscard]] static bool CanInspectFile(keel::StringRef path, keel::ByteRef magicPrefix = {}) noexcept;

    /// Optional custom byte-reader hook for virtual/sandboxed filesystems when path is not directly on host disk.
    void SetVirtualFileReader(VirtualFileReader reader);

    /// Switches between non-blocking background `keel::Thread` loading and immediate synchronous execution.
    void SetAsyncEnabled(bool enabled);
    [[nodiscard]] bool IsAsyncEnabled() const noexcept;

    /// Drops cached file handles and decoded tiles/planes (e.g. on manual refresh).
    void InvalidateAll();
    void InvalidateFile(keel::StringRef path);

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

private:
    struct Impl;
    keel::UniquePtr<Impl> m_impl{};
};

} // namespace guikit::inspector
