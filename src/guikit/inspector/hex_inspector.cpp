#include "guikit/inspector/hex_inspector.hpp"

#include "guikit/core.hpp"
#include "keel/bits.h"
#include "keel/format.h"
#include "keel/math.h"
#include "keel/memory.h"
#include "keel/number.h"
#include "keel/time.h"
#include "keel/utf8.h"

namespace guikit::inspector {

namespace {

constexpr char kHexDigits[17] = "0123456789ABCDEF";

keel::i32 HexVal(char c) noexcept {
    if (c >= '0' && c <= '9') return keel::as<keel::i32>(c - '0');
    if (c >= 'a' && c <= 'f') return keel::as<keel::i32>(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return keel::as<keel::i32>(c - 'A' + 10);
    return -1;
}

bool ParseOffsetText(keel::StringRef s, keel::u64& outOffset) noexcept {
    s = s.trim();
    if (s.empty()) return false;
    bool hex = false;
    if (s.size() >= 2u && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        hex = true;
        s = s.substr(2u);
    } else if (s.back() == 'h' || s.back() == 'H') {
        hex = true;
        s = s.substr(0u, s.size() - 1u);
    } else {
        for (keel::usize i = 0u; i < s.size(); ++i) {
            if ((s[i] >= 'a' && s[i] <= 'f') || (s[i] >= 'A' && s[i] <= 'F')) {
                hex = true;
                break;
            }
        }
    }
    if (s.empty()) return false;
    keel::u64 val = 0u;
    if (hex) {
        for (keel::usize i = 0u; i < s.size(); ++i) {
            if (s[i] == '_') continue;
            const keel::i32 hv = HexVal(s[i]);
            if (hv < 0) return false;
            val = (val << 4u) | keel::as<keel::u64>(hv);
        }
        outOffset = val;
        return true;
    }
    for (keel::usize i = 0u; i < s.size(); ++i) {
        if (s[i] == '_') continue;
        if (s[i] < '0' || s[i] > '9') return false;
        val = val * 10u + keel::as<keel::u64>(s[i] - '0');
    }
    outOffset = val;
    return true;
}

bool ParseHexPattern(keel::StringRef text, keel::Array<keel::u8>& outNeedle) {
    outNeedle.clear();
    keel::i32 hiNibble = -1;
    for (keel::usize i = 0u; i < text.size(); ++i) {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == ',' || c == '-' || c == ':') {
            if (hiNibble >= 0) {
                outNeedle.push_back(keel::as<keel::u8>(hiNibble));
                hiNibble = -1;
            }
            continue;
        }
        if (c == 'x' || c == 'X') {
            if (hiNibble == 0) {
                hiNibble = -1;
                continue;
            }
            return false;
        }
        const keel::i32 hv = HexVal(c);
        if (hv < 0) return false;
        if (hiNibble < 0) {
            hiNibble = hv;
        } else {
            outNeedle.push_back(keel::as<keel::u8>((hiNibble << 4) | hv));
            hiNibble = -1;
        }
    }
    if (hiNibble >= 0) {
        outNeedle.push_back(keel::as<keel::u8>(hiNibble));
    }
    return !outNeedle.empty();
}

void FormatHexOffset64(keel::u64 offset, keel::u64 totalBytes, char (&buf)[24], keel::usize& outLen) noexcept {
    if (totalBytes > 0xFFFFFFFFULL) {
        for (keel::usize i = 0u; i < 8u; ++i) {
            buf[i] = kHexDigits[(offset >> ((11u - i) * 4u)) & 0xFu];
        }
        buf[8] = ':';
        for (keel::usize i = 0u; i < 4u; ++i) {
            buf[9u + i] = kHexDigits[(offset >> ((3u - i) * 4u)) & 0xFu];
        }
        outLen = 13u;
    } else {
        for (keel::usize i = 0u; i < 8u; ++i) {
            buf[i] = kHexDigits[(offset >> ((7u - i) * 4u)) & 0xFu];
        }
        outLen = 8u;
    }
}

Color ByteCategoryColor(keel::u8 b, const UiTheme& theme) noexcept {
    if (b == 0x00u) {
        return theme.palette.textMuted.WithAlpha(132u);
    }
    if (b == 0x09u || b == 0x0Au || b == 0x0Du) {
        return theme.GetSemanticAccent(UiVariant::Info);
    }
    if (b >= 0x20u && b <= 0x7Eu) {
        return theme.palette.textPrimary;
    }
    if (b == 0xFFu) {
        return theme.GetSemanticAccent(UiVariant::Warning);
    }
    return theme.GetSemanticAccent(UiVariant::Primary);
}

} // namespace

void HexInspector::ResetForTarget() noexcept {
    m_grid.Reset();
    m_gridAutoFitPrimed = false;
    m_pages.clear();
    m_knownTotalBytes = 0u;
    m_activeSearch = ActiveSearchState{};
    m_searchStatus.clear();
    m_selectedInterpRow = -1;
    m_pendingFindFocus = false;
    m_pendingGotoFocus = false;
}

void HexInspector::CancelSearch() noexcept {
    if (m_activeSearch.active) {
        m_activeSearch.active = false;
        m_searchStatus = keel::String::from("Search cancelled");
    }
}

bool HexInspector::FindPattern(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 totalBytes,
    keel::StringRef query,
    HexSearchMode mode,
    bool forward
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        if (!m_targetKey.empty()) {
            ResetForTarget();
        }
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
    } else if (m_syncedGen != gen) {
        m_pages.clear();
        m_syncedGen = gen;
    }
    m_searchInput = keel::String::from(query);
    m_searchMode = mode;
    m_knownTotalBytes = totalBytes;
    return StartSearch(ui, source, rootUri, path, totalBytes, forward);
}

keel::u64 HexInspector::SelectedOffset() const noexcept {
    if (!m_grid.HasSelection()) {
        return 0u;
    }
    const keel::u64 row = m_grid.ActiveRow();
    const keel::u64 col = m_grid.ActiveCol();
    const keel::u64 byteCol = col < kBytesPerRow ? col : 0u;
    const keel::u64 off = row * kBytesPerRow + byteCol;
    if (m_knownTotalBytes > 0u && off >= m_knownTotalBytes) {
        return m_knownTotalBytes - 1u;
    }
    return off;
}

void HexInspector::JumpToOffset(keel::u64 byteOffset, keel::u64 totalBytes) noexcept {
    if (totalBytes > 0u && byteOffset >= totalBytes) {
        byteOffset = totalBytes - 1u;
    }
    const keel::u64 row = byteOffset / kBytesPerRow;
    const keel::u64 col = byteOffset % kBytesPerRow;
    m_grid.SetSelection(row, col, row, col);
    const keel::f64 targetScroll = row > 4u ? keel::as<keel::f64>(row - 4u) : 0.0;
    m_grid.SetScrollRow(targetScroll);
}

const InspectByteWindow* HexInspector::FetchPage(
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 pageIndex,
    bool& ioPending
) {
    const keel::u64 gen = source.Generation();
    for (keel::usize i = 0u; i < m_pages.size(); ++i) {
        if (m_pages[i].pageIndex == pageIndex && m_pages[i].generation == gen) {
            return &m_pages[i].window;
        }
    }

    InspectByteWindow win{};
    bool pending = false;
    if (source.QueryByteWindow(rootUri, path, pageIndex * kPageBytes, kPageBytes, win, pending)) {
        if (win.totalBytes > 0u) {
            m_knownTotalBytes = win.totalBytes;
        }
        if (m_pages.size() >= kMaxCachedPages) {
            m_pages.erase(0u);
        }
        CachedPage entry{};
        entry.pageIndex = pageIndex;
        entry.generation = gen;
        entry.window = keel::move(win);
        m_pages.push_back(keel::move(entry));
        return &m_pages.back().window;
    }
    if (pending) {
        ioPending = true;
    }
    return nullptr;
}

bool HexInspector::ReadBytesAt(
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 offset,
    keel::u8* dst,
    keel::usize maxLen,
    keel::usize& outRead,
    bool& ioPending
) {
    outRead = 0u;
    while (outRead < maxLen) {
        const keel::u64 curOff = offset + outRead;
        if (m_knownTotalBytes > 0u && curOff >= m_knownTotalBytes) {
            break;
        }
        const keel::u64 pageIdx = curOff / kPageBytes;
        const InspectByteWindow* page = FetchPage(source, rootUri, path, pageIdx, ioPending);
        if (!page) {
            return outRead > 0u;
        }
        if (curOff < page->offset) {
            break;
        }
        const keel::usize rel = keel::as<keel::usize>(curOff - page->offset);
        if (rel >= page->bytes.size()) {
            break;
        }
        const keel::usize avail = page->bytes.size() - rel;
        const keel::usize take = avail < (maxLen - outRead) ? avail : (maxLen - outRead);
        keel::mem_copy(dst + outRead, page->bytes.data() + rel, take);
        outRead += take;
        if (page->bytes.size() < kPageBytes) {
            break;
        }
    }
    return outRead > 0u;
}

bool HexInspector::StartSearch(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 totalBytes,
    bool forward
) {
    m_activeSearch = ActiveSearchState{};
    m_searchStatus.clear();
    if (totalBytes == 0u) {
        m_searchStatus = keel::String::from("Empty buffer");
        return false;
    }

    keel::Array<keel::u8> needle{};
    if (m_searchMode == HexSearchMode::Hex) {
        if (!ParseHexPattern(m_searchInput.as_ref(), needle)) {
            m_searchStatus = keel::String::from("Invalid hex byte pattern");
            return false;
        }
    } else {
        const keel::StringRef s = m_searchInput.as_ref();
        if (s.empty()) {
            return false;
        }
        needle.resize(s.size());
        keel::mem_copy(needle.data(), s.data(), s.size());
    }
    if (needle.size() > totalBytes) {
        m_searchStatus = keel::String::from("No match found");
        return false;
    }

    const keel::u64 cur = SelectedOffset();
    m_activeSearch.active = true;
    m_activeSearch.forward = forward;
    m_activeSearch.wrapped = false;
    m_activeSearch.needle = keel::move(needle);
    m_activeSearch.totalBytes = totalBytes;
    m_activeSearch.scannedBytes = 0u;

    if (forward) {
        const keel::u64 startPos = (m_grid.HasSelection() && (cur + 1u) < totalBytes) ? (cur + 1u) : 0u;
        m_activeSearch.originOffset = startPos;
        m_activeSearch.cursor = startPos;
    } else {
        const keel::u64 endExcl = (m_grid.HasSelection() && cur > 0u)
            ? keel::min<keel::u64>(totalBytes, cur + m_activeSearch.needle.size() - 1u)
            : totalBytes;
        m_activeSearch.originOffset = endExcl;
        m_activeSearch.cursor = endExcl;
    }

    StepSearch(ui, source, rootUri, path);
    return m_activeSearch.active || m_searchStatus.as_ref().starts_with("Match");
}

void HexInspector::StepSearch(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path
) {
    if (!m_activeSearch.active) {
        return;
    }

    static constexpr keel::u32 kScanChunk = 65536u;
    static constexpr keel::u64 kFrameBudgetNs = 2'500'000ULL; // 2.5 ms per UI frame max

    const keel::u64 deadlineNs = keel::monotonic_ns() + kFrameBudgetNs;
    const keel::usize nLen = m_activeSearch.needle.size();
    const keel::u64 total = m_activeSearch.totalBytes;

    while (m_activeSearch.active) {
        if (m_activeSearch.forward) {
            const keel::u64 segEnd = m_activeSearch.wrapped
                ? keel::min<keel::u64>(total, m_activeSearch.originOffset + nLen - 1u)
                : total;

            if (m_activeSearch.cursor + nLen > segEnd) {
                if (!m_activeSearch.wrapped && m_activeSearch.originOffset > 0u) {
                    m_activeSearch.wrapped = true;
                    m_activeSearch.cursor = 0u;
                    continue;
                }
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("No match found");
                return;
            }

            const keel::u64 remain = segEnd - m_activeSearch.cursor;
            const keel::u32 ask = keel::as<keel::u32>(
                remain < (kScanChunk + nLen - 1u) ? remain : (kScanChunk + nLen - 1u)
            );
            InspectByteWindow win{};
            bool pending = false;
            if (!source.QueryByteWindow(rootUri, path, m_activeSearch.cursor, ask, win, pending)) {
                if (pending) {
                    const keel::f64 pct = total > 0u
                        ? (100.0 * keel::as<keel::f64>(keel::min(total, m_activeSearch.scannedBytes)) / keel::as<keel::f64>(total))
                        : 0.0;
                    m_searchStatus = keel::format("Scanning {:.0f}%...", pct);
                    ui.RequestRepaint(1);
                    return;
                }
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("Read error during search");
                return;
            }
            if (win.bytes.size() < nLen) {
                if (!m_activeSearch.wrapped && m_activeSearch.originOffset > 0u) {
                    m_activeSearch.wrapped = true;
                    m_activeSearch.cursor = 0u;
                    continue;
                }
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("No match found");
                return;
            }

            const keel::usize relHit = keel::mem_find(
                win.bytes.data(), win.bytes.size(),
                m_activeSearch.needle.data(), nLen
            );
            if (relHit != keel::kInvalidIndex) {
                const keel::u64 hit = win.offset + relHit;
                JumpToOffset(hit, total);
                m_activeSearch.active = false;
                m_searchStatus = keel::format(
                    "Match at 0x{:X}{}",
                    hit,
                    m_activeSearch.wrapped ? " (wrapped)" : ""
                );
                return;
            }

            const keel::u64 advance = win.bytes.size() - nLen + 1u;
            m_activeSearch.cursor += advance;
            m_activeSearch.scannedBytes += advance;
        } else {
            const keel::u64 segFloor = m_activeSearch.wrapped
                ? (m_activeSearch.originOffset > (nLen - 1u) ? (m_activeSearch.originOffset - (nLen - 1u)) : 0u)
                : 0u;

            if (m_activeSearch.cursor < segFloor + nLen) {
                if (!m_activeSearch.wrapped && m_activeSearch.originOffset < total) {
                    m_activeSearch.wrapped = true;
                    m_activeSearch.cursor = total;
                    continue;
                }
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("No match found");
                return;
            }

            const keel::u64 availSpan = m_activeSearch.cursor - segFloor;
            const keel::u32 ask = keel::as<keel::u32>(
                availSpan < (kScanChunk + nLen - 1u) ? availSpan : (kScanChunk + nLen - 1u)
            );
            const keel::u64 chunkStart = m_activeSearch.cursor - ask;
            InspectByteWindow win{};
            bool pending = false;
            if (!source.QueryByteWindow(rootUri, path, chunkStart, ask, win, pending)) {
                if (pending) {
                    const keel::f64 pct = total > 0u
                        ? (100.0 * keel::as<keel::f64>(keel::min(total, m_activeSearch.scannedBytes)) / keel::as<keel::f64>(total))
                        : 0.0;
                    m_searchStatus = keel::format("Scanning {:.0f}%...", pct);
                    ui.RequestRepaint(1);
                    return;
                }
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("Read error during search");
                return;
            }
            if (win.bytes.size() < nLen) {
                m_activeSearch.active = false;
                m_searchStatus = keel::String::from("No match found");
                return;
            }

            const keel::usize relHit = keel::mem_rfind(
                win.bytes.data(), win.bytes.size(),
                m_activeSearch.needle.data(), nLen
            );
            if (relHit != keel::kInvalidIndex) {
                const keel::u64 hit = win.offset + relHit;
                JumpToOffset(hit, total);
                m_activeSearch.active = false;
                m_searchStatus = keel::format(
                    "Match at 0x{:X}{}",
                    hit,
                    m_activeSearch.wrapped ? " (wrapped)" : ""
                );
                return;
            }

            const keel::u64 stepBack = win.bytes.size() - nLen + 1u;
            m_activeSearch.cursor = (chunkStart + (nLen - 1u) > segFloor) ? (chunkStart + nLen - 1u) : segFloor;
            m_activeSearch.scannedBytes += stepBack;
        }

        if (keel::monotonic_ns() >= deadlineNs) {
            const keel::f64 pct = total > 0u
                ? (100.0 * keel::as<keel::f64>(keel::min(total, m_activeSearch.scannedBytes)) / keel::as<keel::f64>(total))
                : 0.0;
            m_searchStatus = keel::format("Scanning {:.0f}%...", pct);
            ui.RequestRepaint(1);
            return;
        }
    }
}

void HexInspector::RenderToolbarControls(ToolbarScope& tb, Context& ui) {
    keel::discard(ui);
    tb.Option(m_bigEndian, false, {
        .text = "LE",
        .tooltip = "Interpret multi-byte numbers as Little-Endian"
    });
    tb.Option(m_bigEndian, true, {
        .text = "BE",
        .tooltip = "Interpret multi-byte numbers as Big-Endian"
    });
    tb.Separator();
    tb.Toggle(m_showInterpreter, {
        .text = "Interpreter",
        .icon = Icon::PanelRight(),
        .tooltip = "Toggle live numeric & UTF-8 Data Interpreter panel"
    });
}

void HexInspector::Render(
    Context& ui,
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectBinaryMeta& meta,
    bool showInternalToolbar
) {
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();
    if (m_targetKey != key) {
        ResetForTarget();
        m_targetKey = keel::move(key);
        m_syncedGen = gen;
        m_knownTotalBytes = meta.totalBytes;
    } else if (m_syncedGen != gen) {
        m_pages.clear();
        m_syncedGen = gen;
        if (meta.totalBytes > 0u) {
            m_knownTotalBytes = meta.totalBytes;
        }
    }

    bool anyPending = false;
    if (m_knownTotalBytes == 0u) {
        keel::discard(FetchPage(source, rootUri, path, 0u, anyPending));
    }
    const keel::u64 totalBytes = m_knownTotalBytes > 0u ? m_knownTotalBytes : meta.totalBytes;
    const keel::u64 totalRows = totalBytes > 0u ? ((totalBytes + kBytesPerRow - 1u) / kBytesPerRow) : 0u;

    if (m_activeSearch.active) {
        StepSearch(ui, source, rootUri, path);
    }

    if (ui.ConsumeAction(KeyAction::Find)) {
        m_searchOpen = true;
        m_gotoOpen = false;
        m_pendingFindFocus = true;
    } else if (ui.ConsumeAction(KeyAction::GoToLine)) {
        m_gotoOpen = true;
        m_searchOpen = false;
        m_pendingGotoFocus = true;
    } else if (m_searchOpen && !m_searchInput.empty()) {
        if (ui.ConsumeAction(KeyAction::FindNext)) {
            keel::discard(StartSearch(ui, source, rootUri, path, totalBytes, true));
        } else if (ui.ConsumeAction(KeyAction::FindPrev)) {
            keel::discard(StartSearch(ui, source, rootUri, path, totalBytes, false));
        }
    }

    auto copySelectedBytes = [&](keel::i32 mode) {
        if (totalBytes == 0u) return;
        keel::u64 startOff = SelectedOffset();
        keel::u64 endOff = startOff + 15u < totalBytes ? (startOff + 15u) : (totalBytes - 1u);
        if (m_grid.HasSelection()) {
            const keel::u64 r0 = keel::min(m_grid.AnchorRow(), m_grid.ActiveRow());
            const keel::u64 r1 = keel::max(m_grid.AnchorRow(), m_grid.ActiveRow());
            const keel::u64 c0 = keel::min(m_grid.AnchorCol(), m_grid.ActiveCol());
            const keel::u64 c1 = keel::max(m_grid.AnchorCol(), m_grid.ActiveCol());
            if (c0 == kBytesPerRow && c1 == kBytesPerRow) {
                startOff = r0 * kBytesPerRow;
                endOff = (r1 + 1u) * kBytesPerRow - 1u;
            } else {
                startOff = r0 * kBytesPerRow + (c0 < kBytesPerRow ? c0 : 0u);
                endOff = r1 * kBytesPerRow + (c1 < kBytesPerRow ? c1 : (kBytesPerRow - 1u));
            }
            if (endOff >= totalBytes) endOff = totalBytes - 1u;
        }
        keel::usize count = keel::as<keel::usize>(endOff >= startOff ? (endOff - startOff + 1u) : 1u);
        if (count > 16384u) count = 16384u;

        keel::Array<keel::u8> buf(count, 0u);
        keel::usize got = 0u;
        bool pend = false;
        if (!ReadBytesAt(source, rootUri, path, startOff, buf.data(), count, got, pend) || got == 0u) {
            return;
        }

        keel::String out{};
        if (mode == 0) { // Hex string
            out.reserve(got * 3u);
            for (keel::usize i = 0u; i < got; ++i) {
                if (i > 0u) out.push_back(' ');
                out.push_back(kHexDigits[(buf[i] >> 4u) & 0xFu]);
                out.push_back(kHexDigits[buf[i] & 0xFu]);
            }
        } else if (mode == 1) { // C byte array
            out.append("const uint8_t data[] = {\n    ");
            for (keel::usize i = 0u; i < got; ++i) {
                if (i > 0u) {
                    out.append((i % 12u == 0u) ? ",\n    " : ", ");
                }
                out.append("0x");
                out.push_back(kHexDigits[(buf[i] >> 4u) & 0xFu]);
                out.push_back(kHexDigits[buf[i] & 0xFu]);
            }
            out.append("\n};");
        } else { // Printable ASCII
            out.reserve(got);
            for (keel::usize i = 0u; i < got; ++i) {
                const keel::u8 b = buf[i];
                out.push_back((b >= 0x20u && b <= 0x7Eu) || b == '\n' || b == '\t' ? keel::as<char>(b) : '.');
            }
        }
        ui.SetClipboardText(out.as_ref());
    };

    auto root = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
    keel::discard(root);

    if (showInternalToolbar) {
        auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .size = UiSize::Sm});
        RenderToolbarControls(tb, ui);
        tb.Spacer();
        if (tb.Action({
                .text = "Copy Hex",
                .icon = Icon::Copy(),
                .tooltip = ui.FormatTooltip("Copy selected bytes as hex", KeyAction::Copy)
            }).clicked) {
            copySelectedBytes(0);
        }
        if (tb.Action({
                .text = "Copy C",
                .tooltip = "Copy selected bytes as C uint8_t array"
            }).clicked) {
            copySelectedBytes(1);
        }
        if (tb.Action({
                .text = "Copy ASCII",
                .tooltip = "Copy selected bytes as printable ASCII"
            }).clicked) {
            copySelectedBytes(2);
        }
    }

    const keel::f32 charPx = DataGrid::MeasureMonoCharPx(ui.GetCanvas(), 7.4f);
    const keel::f32 byteColW = keel::max(28.0f, charPx * 2.2f + 12.0f);
    const keel::f32 midByteColW = byteColW + 10.0f;
    const keel::f32 asciiColW = keel::max(140.0f, charPx * 16.5f + 22.0f);
    const UiTheme& theme = ui.GetTheme();

    if (!m_gridAutoFitPrimed) {
        m_grid.SetAutoFitColumns(true);
        m_gridAutoFitPrimed = true;
    }

    auto renderHexGrid = [&]() {
        DataGridOptions gridOpts{};
        gridOpts.rowCount = totalRows;
        gridOpts.colCount = kBytesPerRow + 1u; // 0..15 hex + 16 ASCII
        gridOpts.minColWidth = 26.0f;
        gridOpts.minAutoFitColWidth = 28.0f;
        gridOpts.defaultColWidth = byteColW;
        gridOpts.gutterWidth = keel::max(84.0f, charPx * (totalBytes > 0xFFFFFFFFULL ? 14.0f : 9.5f) + 16.0f);
        gridOpts.cornerText = "OFFSET";
        gridOpts.emptyText = anyPending ? "Reading byte window..." : "Empty binary stream (0 bytes)";
        gridOpts.renderOuterBorder = false;
        gridOpts.readOnly = true;
        gridOpts.contentEpochHash = (gen << 32u) ^ (totalBytes & 0xFFFFFFFFULL);
        gridOpts.completedDataToken = m_pages.size();
        gridOpts.width = SizeMode::Stretch;
        gridOpts.height = SizeMode::Stretch;

        gridOpts.measureColumnContent = [&](
            keel::u64 col,
            keel::u64,
            keel::u64,
            ICanvas*,
            keel::Arena&,
            keel::f32& outBestWidthPx
        ) -> bool {
            if (col == kBytesPerRow) {
                outBestWidthPx = asciiColW;
            } else if (col == 7u) {
                outBestWidthPx = midByteColW;
            } else {
                outBestWidthPx = byteColW;
            }
            return true;
        };

        gridOpts.formatColHeader = [&](keel::u64 col, keel::Arena& arena) -> DataGridColHeader {
            DataGridColHeader hdr{};
            if (col == kBytesPerRow) {
                hdr.title = "ASCII";
                hdr.titleAlign = Alignment::Start;
            } else {
                char hb[2] = {'0', kHexDigits[col & 0xFu]};
                hdr.title = keel::format_arena(arena, "{}", keel::StringRef(hb, 2u));
                hdr.titleAlign = Alignment::Center;
                hdr.accentHighlight = (col == 0u || col == 8u);
            }
            return hdr;
        };

        gridOpts.formatRowHeader = [&](keel::u64 row, keel::u64, keel::Arena& arena) -> DataGridRowHeader {
            char obuf[24]{};
            keel::usize olen = 0u;
            FormatHexOffset64(row * kBytesPerRow, totalBytes, obuf, olen);
            DataGridRowHeader rh{};
            rh.label = keel::format_arena(arena, "{}", keel::StringRef(obuf, olen));
            return rh;
        };

        gridOpts.queryCell = [&](keel::u64 row, keel::u64 col, keel::Arena& arena) -> DataGridCellView {
            DataGridCellView cv{};
            cv.fontStyle = FontStyle::Monospace;
            const keel::u64 rowByteStart = row * kBytesPerRow;
            const keel::u64 pageIdx = rowByteStart / kPageBytes;
            const InspectByteWindow* page = FetchPage(source, rootUri, path, pageIdx, anyPending);
            if (!page) {
                cv.loaded = false;
                cv.text = "..";
                cv.align = Alignment::Center;
                return cv;
            }

            if (col < kBytesPerRow) {
                const keel::u64 byteOff = rowByteStart + col;
                cv.loaded = true;
                cv.align = Alignment::Center;
                if (byteOff >= totalBytes || byteOff < page->offset ||
                    (byteOff - page->offset) >= page->bytes.size()) {
                    cv.text = "";
                    return cv;
                }
                const keel::u8 b = page->bytes[keel::as<keel::usize>(byteOff - page->offset)];
                char hb[2] = {kHexDigits[(b >> 4u) & 0xFu], kHexDigits[b & 0xFu]};
                cv.text = keel::format_arena(arena, "{}", keel::StringRef(hb, 2u));
                cv.textColor = ByteCategoryColor(b, theme);
                return cv;
            }

            // Column 16: 16-char ASCII gutter
            char abuf[kBytesPerRow]{};
            keel::usize alen = 0u;
            for (keel::u32 c = 0u; c < kBytesPerRow; ++c) {
                const keel::u64 byteOff = rowByteStart + c;
                if (byteOff >= totalBytes || byteOff < page->offset ||
                    (byteOff - page->offset) >= page->bytes.size()) {
                    break;
                }
                const keel::u8 b = page->bytes[keel::as<keel::usize>(byteOff - page->offset)];
                abuf[alen++] = (b >= 0x20u && b <= 0x7Eu) ? keel::as<char>(b) : '.';
            }
            cv.loaded = true;
            cv.align = Alignment::Start;
            cv.text = keel::format_arena(arena, "{}", keel::StringRef(abuf, alen));
            cv.textColor = theme.palette.textMuted;
            return cv;
        };

        gridOpts.onCopyRequested = [&]() { copySelectedBytes(0); };

        const FindBarMode effFindMode = ResolveFindBarMode(FindBarMode::Auto, ui.GetZone());
        const FindBarPosition effFindPos = ResolveFindBarPosition(FindBarPosition::Auto, ui.GetZone());
        const bool persistentFind = (effFindMode == FindBarMode::PersistentBar);
        const bool isOverlayMode = (effFindMode == FindBarMode::Overlay);
        const bool isBottomBar = !isOverlayMode && IsFindBarBottom(effFindPos);
        if (persistentFind && !m_gotoOpen) {
            m_searchOpen = true;
        }

        auto renderFindOrGoToBar = [&]() {
            const Padding ovMargin(8.0f, 30.0f, 18.0f, 18.0f);
            const keel::f32 gridW = m_grid.LastGridBounds().w;

            if (m_searchOpen) {
                const bool reqFocus = m_pendingFindFocus;
                m_pendingFindFocus = false;

                FindBarToggle toggles[2] = {
                    {
                        .text = "Hex",
                        .tooltip = "Hex byte pattern (e.g. 89 50 4E 47)",
                        .active = (m_searchMode == HexSearchMode::Hex),
                        .square = false
                    },
                    {
                        .text = "Txt",
                        .tooltip = "ASCII / UTF-8 literal substring",
                        .active = (m_searchMode == HexSearchMode::Ascii),
                        .square = false
                    }
                };

                auto evalStatus = [&](bool qChanged, keel::i32 clickedToggle) -> FindBarStatus {
                    if (clickedToggle == 0) {
                        m_searchMode = HexSearchMode::Hex;
                        m_searchStatus.clear();
                    } else if (clickedToggle == 1) {
                        m_searchMode = HexSearchMode::Ascii;
                        m_searchStatus.clear();
                    }
                    if (qChanged) {
                        if (m_activeSearch.active) {
                            CancelSearch();
                        }
                        m_searchStatus.clear();
                    }

                    keel::StringRef stText = "0/0";
                    UiVariant stVar = UiVariant::Secondary;
                    if (m_activeSearch.active) {
                        const keel::u64 tot = m_activeSearch.totalBytes > 0u ? m_activeSearch.totalBytes : 1u;
                        const keel::f64 pct = 100.0 * keel::as<keel::f64>(keel::min(tot, m_activeSearch.scannedBytes)) /
                                              keel::as<keel::f64>(tot);
                        stText = ui.Format("{:.0f}%", pct);
                    } else if (m_searchStatus.as_ref().starts_with("Match")) {
                        stText = ui.Format("0x{:X}", SelectedOffset());
                    } else if (m_searchStatus.as_ref().starts_with("No match") ||
                               m_searchStatus.as_ref().starts_with("Invalid")) {
                        stText = "0/0";
                        stVar = UiVariant::Danger;
                    }
                    const bool canStep = !m_searchInput.empty() && !m_activeSearch.active && totalBytes > 0u;
                    return FindBarStatus{
                        .text = stText,
                        .variant = stVar,
                        .canPrev = canStep,
                        .canNext = canStep
                    };
                };

                const FindBarResult fo = FindBar(ui, m_searchInput, {
                    .mode = effFindMode,
                    .position = effFindPos,
                    .inFlowContainer = !isOverlayMode,
                    .placeholder = m_searchMode == HexSearchMode::Hex
                        ? "Find hex (89 50)..."
                        : "Find text...",
                    .toggles = keel::ArrayRef<FindBarToggle>(toggles, 2u),
                    .evaluateStatus = evalStatus,
                    .statusWidthDp = 58.0f,
                    .hostFocusId = m_grid.LastGridId(),
                    .requestFocus = reqFocus,
                    .hostMargin = ovMargin,
                    .availableHostWidth = isOverlayMode ? gridW : 0.0f,
                    .size = UiSize::Sm
                });

                if (fo.nextRequested && !m_searchInput.empty()) {
                    keel::discard(StartSearch(ui, source, rootUri, path, totalBytes, true));
                } else if (fo.prevRequested && !m_searchInput.empty()) {
                    keel::discard(StartSearch(ui, source, rootUri, path, totalBytes, false));
                }

                if (persistentFind) {
                    if (fo.blurRequested && m_grid.LastGridId().IsValid()) {
                        ui.RequestFocus(m_grid.LastGridId(), FocusReason::Keyboard);
                    } else if (m_activeSearch.active && ui.ConsumeAction(KeyAction::Cancel)) {
                        CancelSearch();
                    }
                } else if (fo.closeRequested || ui.ConsumeAction(KeyAction::Cancel)) {
                    if (m_activeSearch.active && !fo.closeRequested) {
                        CancelSearch();
                    } else {
                        CancelSearch();
                        m_searchOpen = false;
                        FindBarResult foMut = fo;
                        foMut.DetachFromParent();
                        if (m_grid.LastGridId().IsValid()) {
                            ui.RequestFocus(m_grid.LastGridId(), FocusReason::Keyboard);
                        }
                        ui.RequestRepaint(2);
                    }
                }
            } else if (m_gotoOpen) {
                const bool reqFocus = m_pendingGotoFocus;
                m_pendingGotoFocus = false;

                const GoToBarResult go = GoToBar(ui, m_gotoInput, {
                    .mode = effFindMode,
                    .position = effFindPos,
                    .inFlowContainer = !isOverlayMode,
                    .label = "Offset:",
                    .placeholder = "0x1A40 or 6720",
                    .inputWidthDp = isOverlayMode ? 128.0f : 0.0f,
                    .hostFocusId = m_grid.LastGridId(),
                    .requestFocus = reqFocus,
                    .hostMargin = ovMargin,
                    .availableHostWidth = isOverlayMode ? gridW : 0.0f,
                    .size = UiSize::Sm
                });

                if (go.submitted) {
                    keel::u64 targetOff = 0u;
                    if (ParseOffsetText(m_gotoInput.as_ref(), targetOff)) {
                        JumpToOffset(targetOff, totalBytes);
                        m_gotoOpen = false;
                        if (persistentFind) {
                            m_searchOpen = true;
                        }
                        GoToBarResult goMut = go;
                        goMut.DetachFromParent();
                        if (m_grid.LastGridId().IsValid()) {
                            ui.RequestFocus(m_grid.LastGridId(), FocusReason::Keyboard);
                        }
                        ui.RequestRepaint(2);
                    }
                } else if (go.closeRequested || ui.ConsumeAction(KeyAction::Cancel)) {
                    m_gotoOpen = false;
                    if (persistentFind) {
                        m_searchOpen = true;
                    }
                    GoToBarResult goMut = go;
                    goMut.DetachFromParent();
                    if (m_grid.LastGridId().IsValid()) {
                        ui.RequestFocus(m_grid.LastGridId(), FocusReason::Keyboard);
                    }
                    ui.RequestRepaint(2);
                }
            }
        };

        auto gridHost = Box(ui, {
            .direction = FlexDirection::Column,
            .gap = 0.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch,
            .clipChildren = true
        });
        keel::discard(gridHost);

        if (!isOverlayMode && !isBottomBar) {
            renderFindOrGoToBar();
        }

        m_grid.Render(ui, gridOpts);

        if (isOverlayMode || isBottomBar) {
            renderFindOrGoToBar();
        }
    };

    auto renderInterpreter = [&]() {
        auto panel = Column(ui, {.gap = 0.0f, .width = SizeMode::Stretch, .height = SizeMode::Stretch});
        keel::discard(panel);

        const keel::u64 selOff = SelectedOffset();
        keel::u8 sample[16]{};
        keel::usize avail = 0u;
        if (totalBytes > 0u) {
            keel::discard(ReadBytesAt(source, rootUri, path, selOff, sample, sizeof(sample), avail, anyPending));
        }

        {
            auto hdr = Row(ui, {
                .gap = 8.0f,
                .padding = Padding::Symmetric(10.0f, 6.0f),
                .align = Alignment::Center,
                .width = SizeMode::Stretch,
                .height = SizeMode::Fit
            });
            keel::discard(hdr);
            Text(ui, "Data Interpreter", {.role = TextRole::LabelMedium});
            Spacer(ui);
            Tag(ui, m_bigEndian ? "Big-Endian" : "Little-Endian", {
                .size = UiSize::Sm,
                .variant = UiVariant::Info
            });
        }

        struct InterpRow {
            keel::String label;
            keel::String value;
        };
        keel::Array<InterpRow> rows{};
        rows.reserve(13u);

        auto pushRow = [&](keel::StringRef lbl, keel::String val) {
            rows.push_back(InterpRow{keel::String::from(lbl), keel::move(val)});
        };

        pushRow("Offset", keel::format("0x{:X} ({})", selOff, selOff));

        if (avail >= 1u) {
            const keel::u8 u8v = sample[0];
            const keel::i8 i8v = keel::as<keel::i8>(u8v);
            char bits[9]{};
            for (keel::usize b = 0u; b < 8u; ++b) {
                bits[b] = ((u8v >> (7u - b)) & 1u) != 0u ? '1' : '0';
            }
            pushRow("Binary (8-bit)", keel::String::from(keel::StringRef(bits, 8u)));
            pushRow("Int8 / UInt8", keel::format("{} / {}", i8v, u8v));
        } else {
            pushRow("Binary (8-bit)", keel::String::from("-"));
            pushRow("Int8 / UInt8", keel::String::from("-"));
        }

        if (avail >= 2u) {
            const keel::u16 u16v = m_bigEndian ? keel::read_be16(sample) : keel::read_le16(sample);
            const keel::i16 i16v = keel::as<keel::i16>(u16v);
            pushRow("Int16", keel::format("{}", i16v));
            pushRow("UInt16", keel::format("{}", u16v));
        } else {
            pushRow("Int16 / UInt16", keel::String::from("-"));
        }

        if (avail >= 4u) {
            const keel::u32 u32v = m_bigEndian ? keel::read_be32(sample) : keel::read_le32(sample);
            const keel::i32 i32v = keel::as<keel::i32>(u32v);
            keel::f32 f32v = 0.0f;
            keel::mem_copy(&f32v, &u32v, sizeof(f32v));
            pushRow("Int32", keel::format("{}", i32v));
            pushRow("UInt32", keel::format("{} (0x{:08X})", u32v, u32v));
            pushRow("Float32", FormatInspectNumber(keel::as<keel::f64>(f32v), InspectNumberFormat::Compact, 6));
        } else {
            pushRow("Int32 / UInt32", keel::String::from("-"));
            pushRow("Float32", keel::String::from("-"));
        }

        if (avail >= 8u) {
            const keel::u64 u64v = m_bigEndian ? keel::read_be64(sample) : keel::read_le64(sample);
            const keel::i64 i64v = keel::as<keel::i64>(u64v);
            keel::f64 f64v = 0.0;
            keel::mem_copy(&f64v, &u64v, sizeof(f64v));
            pushRow("Int64", keel::format("{}", i64v));
            pushRow("UInt64", keel::format("{}", u64v));
            pushRow("Float64", FormatInspectNumber(f64v, InspectNumberFormat::Compact, 10));
        } else {
            pushRow("Int64 / UInt64", keel::String::from("-"));
            pushRow("Float64", keel::String::from("-"));
        }

        if (avail >= 1u) {
            const keel::StringRef utf8View(reinterpret_cast<const char*>(sample), avail < 4u ? avail : 4u);
            keel::usize cursor = 0u;
            const keel::u32 cp = keel::utf8_decode_next(utf8View, cursor);
            if (cp != 0xFFFDu && cp >= 0x20u && cp != 0x7Fu) {
                pushRow("UTF-8", keel::format("'{}' (U+{:04X})", utf8View.substr(0u, cursor), cp));
            } else {
                pushRow("UTF-8", keel::format("U+{:04X}", cp));
            }
        }

        TableColumn cols[2] = {
            {.title = "Type",  .width = 114.0f, .minWidth = 84.0f},
            {.title = "Value", .flex = 1.0f,    .minWidth = 110.0f}
        };
        auto tbl = Table(ui, keel::ArrayRef<TableColumn>(cols, 2u), {
            .totalRows = rows.size(),
            .selectedRow = m_selectedInterpRow,
            .size = UiSize::Sm,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch,
            .border = {.width = 0.0f}
        });
        while (auto r = tbl.NextRow()) {
            const auto& item = rows[r.Index()];
            tbl.TextCell(item.label.as_ref());
            tbl.TextCell(item.value.as_ref());
            if (r.DoubleClicked()) {
                ui.SetClipboardText(item.value.as_ref());
            }
        }
    };

    if (m_showInterpreter) {
        auto split = SplitView(ui, m_splitRatio, {
            .orientation = Orientation::Horizontal,
            .minRatio = 0.35f,
            .maxRatio = 0.88f,
            .minFirstSize = 320.0f,
            .minSecondSize = 220.0f,
            .width = SizeMode::Stretch,
            .height = SizeMode::Stretch
        });
        {
            auto left = split.First();
            keel::discard(left);
            renderHexGrid();
        }
        {
            auto right = split.Second();
            keel::discard(right);
            renderInterpreter();
        }
    } else {
        renderHexGrid();
    }

    // Compact bottom status bar
    {
        auto sb = StatusBar(ui, {.size = UiSize::Sm});
        keel::discard(sb);
        const keel::u64 off = SelectedOffset();
        Text(ui, ui.Format("Offset: 0x{:X} ({})", off, off), {
            .role = TextRole::CodeSmall
        });
        Spacer(ui);
        if (!meta.mimeType.empty()) {
            Text(ui, meta.mimeType.as_ref(), {
                .role = TextRole::CodeSmall,
                .variant = UiVariant::Muted
            });
        }
        Text(ui, ui.Format("Size: {} ({} bytes)", FormatHumanBytes(totalBytes).as_ref(), totalBytes), {
            .role = TextRole::CodeSmall,
            .variant = UiVariant::Muted
        });
    }

    if (anyPending) {
        ui.RequestRepaint(2);
    }
}

} // namespace guikit::inspector
