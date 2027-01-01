#pragma once

#include "guikit/context.hpp"
#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/surfaces/toolbar.hpp"
#include "guikit/views/data_grid.hpp"
#include "keel/array.h"
#include "keel/core.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Search input mode inside `HexInspector`.
enum class HexSearchMode : keel::u8 {
    Hex   = 0u, ///< Space-separated or contiguous hex bytes (e.g. "89 50 4E 47" or "4D5A")
    Ascii = 1u  ///< Case-sensitive UTF-8 / ASCII literal substring
};

/// Virtualized 64-bit Hex & Binary Data Interpreter Inspector (`O(visible rows)` via `QueryByteWindow`).
/// Supports multi-gigabyte streams without full-file loading, `8+8` semantic hex coloring, ASCII column,
/// live Little/Big-Endian Data Interpreter (`i8/u8..i64/u64`, `f32`, `f64`, `UTF-8`), Go to Offset,
/// Hex/ASCII search, and Copy as Hex / C Array / ASCII.
class HexInspector {
public:
    static constexpr keel::u32 kBytesPerRow = 16u;
    static constexpr keel::u32 kPageBytes = 16384u;
    static constexpr keel::usize kMaxCachedPages = 16u;

    HexInspector() = default;
    ~HexInspector() noexcept = default;

    HexInspector(const HexInspector&) = delete;
    HexInspector& operator=(const HexInspector&) = delete;

    void ResetForTarget() noexcept;

    void RenderToolbarControls(ToolbarScope& tb, Context& ui);

    void Render(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectBinaryMeta& meta,
        bool showInternalToolbar = false
    );

    void JumpToOffset(keel::u64 byteOffset, keel::u64 totalBytes) noexcept;
    bool FindPattern(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 totalBytes,
        keel::StringRef query,
        HexSearchMode mode = HexSearchMode::Hex,
        bool forward = true
    );
    void CancelSearch() noexcept;
    void OpenFind() noexcept {
        m_searchOpen = true;
        m_gotoOpen = false;
        m_pendingFindFocus = true;
    }
    void OpenGoToOffset() noexcept {
        m_gotoOpen = true;
        m_searchOpen = false;
        m_pendingGotoFocus = true;
    }
    [[nodiscard]] bool IsSearchOpen() const noexcept { return m_searchOpen; }
    [[nodiscard]] bool IsGoToOpen() const noexcept { return m_gotoOpen; }

    [[nodiscard]] bool IsSearching() const noexcept { return m_activeSearch.active; }
    [[nodiscard]] keel::StringRef SearchStatus() const noexcept { return m_searchStatus.as_ref(); }
    [[nodiscard]] keel::u64 SelectedOffset() const noexcept;
    [[nodiscard]] bool ShowInterpreter() const noexcept { return m_showInterpreter; }
    void SetShowInterpreter(bool show) noexcept { m_showInterpreter = show; }

    [[nodiscard]] bool BigEndian() const noexcept { return m_bigEndian; }
    void SetBigEndian(bool bigEndian) noexcept { m_bigEndian = bigEndian; }

private:
    struct CachedPage {
        keel::u64 pageIndex = 0u;
        keel::u64 generation = 0u;
        InspectByteWindow window{};
    };

    const InspectByteWindow* FetchPage(
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 pageIndex,
        bool& ioPending
    );

    bool ReadBytesAt(
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 offset,
        keel::u8* dst,
        keel::usize maxLen,
        keel::usize& outRead,
        bool& ioPending
    );

    bool StartSearch(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 totalBytes,
        bool forward
    );

    void StepSearch(
        Context& ui,
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path
    );

    struct ActiveSearchState {
        bool active = false;
        bool forward = true;
        bool wrapped = false;
        keel::Array<keel::u8> needle{};
        keel::u64 originOffset = 0u;
        keel::u64 cursor = 0u;
        keel::u64 totalBytes = 0u;
        keel::u64 scannedBytes = 0u;
    };

    DataGrid m_grid{};
    bool m_gridAutoFitPrimed = false;
    bool m_showInterpreter = true;
    bool m_bigEndian = false;
    keel::f32 m_splitRatio = 0.68f;

    bool m_gotoOpen = false;
    bool m_pendingGotoFocus = false;
    keel::String m_gotoInput{};
    bool m_searchOpen = false;
    bool m_pendingFindFocus = false;
    HexSearchMode m_searchMode = HexSearchMode::Hex;
    keel::String m_searchInput{};
    keel::String m_searchStatus{};
    ActiveSearchState m_activeSearch{};
    keel::i32 m_selectedInterpRow = -1;

    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::u64 m_knownTotalBytes = 0u;
    keel::Array<CachedPage> m_pages{};
};

} // namespace guikit::inspector
