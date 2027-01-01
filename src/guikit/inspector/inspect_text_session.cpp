#include "guikit/inspector/inspect_text_session.hpp"

namespace guikit::inspector {

namespace {

bool IsFenceLine(keel::StringRef line, char& ioFenceChar, keel::usize& ioFenceLen) noexcept {
    keel::usize pos = 0u;
    keel::usize indent = 0u;
    while (pos < line.size() && line[pos] == ' ' && indent < 4u) {
        ++pos;
        ++indent;
    }
    if (indent >= 4u || pos >= line.size()) {
        return false;
    }
    const char ch = line[pos];
    if (ch != '`' && ch != '~') {
        return false;
    }
    keel::usize run = 0u;
    while (pos + run < line.size() && line[pos + run] == ch) {
        ++run;
    }
    if (run < 3u) {
        return false;
    }
    if (ioFenceLen == 0u) {
        ioFenceChar = ch;
        ioFenceLen = run;
        return true;
    }
    if (ch == ioFenceChar && run >= ioFenceLen) {
        keel::usize tail = pos + run;
        while (tail < line.size() && (line[tail] == ' ' || line[tail] == '\t' || line[tail] == '\r')) {
            ++tail;
        }
        if (tail == line.size()) {
            ioFenceChar = '\0';
            ioFenceLen = 0u;
            return true;
        }
    }
    return false;
}

/// Checks if `line` is a Markdown task list item (`- [ ]`, `* [x]`, `1. [ ]`, optional blockquote `>` prefix)
/// and returns the 0-based byte offset of the checkbox state character inside `line` (or `keel::usize(-1)` if none).
keel::usize FindTaskCheckboxColInLine(keel::StringRef line) noexcept {
    keel::usize p = 0u;
    while (p < line.size()) {
        while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) {
            ++p;
        }
        if (p < line.size() && line[p] == '>') {
            ++p;
            continue;
        }
        break;
    }
    if (p >= line.size()) {
        return keel::kInvalidIndex;
    }

    if (line[p] == '-' || line[p] == '*' || line[p] == '+') {
        ++p;
    } else if (line[p] >= '0' && line[p] <= '9') {
        while (p < line.size() && line[p] >= '0' && line[p] <= '9') {
            ++p;
        }
        if (p >= line.size() || (line[p] != '.' && line[p] != ')')) {
            return keel::kInvalidIndex;
        }
        ++p;
    } else {
        return keel::kInvalidIndex;
    }

    if (p >= line.size() || (line[p] != ' ' && line[p] != '\t')) {
        return keel::kInvalidIndex;
    }
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) {
        ++p;
    }
    if (p + 3u > line.size() || line[p] != '[' || line[p + 2u] != ']') {
        return keel::kInvalidIndex;
    }
    const char state = line[p + 1u];
    if (state != ' ' && state != 'x' && state != 'X') {
        return keel::kInvalidIndex;
    }
    if (p + 3u < line.size() && line[p + 3u] != ' ' && line[p + 3u] != '\t' && line[p + 3u] != '\r') {
        return keel::kInvalidIndex;
    }
    return p + 1u;
}

} // namespace

void InspectTextSession::Reset() noexcept {
    m_document.Clear();
    m_targetKey.clear();
    m_syncedGen = 0u;
    m_cleanRevision = m_document.Revision();
    m_encoding = keel::TextEncoding::Utf8;
    m_eol = keel::EolKind::Lf;
    m_hasBom = false;
    m_writable = false;
    m_isWindowed = false;
    m_loaded = false;
    m_editingUnlocked = false;
    m_hasPendingWindowRequest = false;
    m_windowOffset = 0u;
    m_requestedWindowOffset = 0u;
    m_totalBytes = 0u;
    m_saveError.clear();
    m_flatCacheRev = 0xFFFFFFFFFFFFFFFFULL;
    m_flatCache.clear();
}

void InspectTextSession::ApplyPayload(
    keel::String key,
    keel::u64 sourceGen,
    const InspectTextPayload& payload,
    InspectorEditMode editMode
) {
    m_targetKey = keel::move(key);
    m_syncedGen = sourceGen;
    m_document.SetText(payload.utf8Text.as_ref());
    m_cleanRevision = m_document.Revision();
    m_encoding = payload.encoding;
    m_eol = (payload.eol == keel::EolKind::Mixed)
        ? keel::EolKind::Lf
        : payload.eol;
    m_hasBom = payload.hasBom;
    m_writable = payload.writable && !payload.isWindowed && (editMode != InspectorEditMode::ReadOnly);
    m_isWindowed = payload.isWindowed;
    m_windowOffset = payload.windowOffset;
    m_requestedWindowOffset = payload.windowOffset;
    m_hasPendingWindowRequest = false;
    m_totalBytes = payload.totalBytes > 0u
        ? payload.totalBytes
        : keel::as<keel::u64>(payload.utf8Text.size());
    m_loaded = true;
    m_editingUnlocked = m_writable && (editMode == InspectorEditMode::Editable);
    m_saveError.clear();
    m_flatCacheRev = 0xFFFFFFFFFFFFFFFFULL;
}

bool InspectTextSession::EnsureLoaded(
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    const InspectTextMeta& meta,
    InspectorEditMode editMode,
    bool& outPending
) {
    keel::discard(meta);
    outPending = false;
    keel::String key = FormatInspectPathKey(rootUri, path);
    const keel::u64 gen = source.Generation();

    if (m_loaded && m_targetKey == key && !m_hasPendingWindowRequest) {
        if (m_syncedGen == gen || IsDirty()) {
            return true;
        }
    }

    const keel::u64 askOffset = (m_targetKey == key && m_hasPendingWindowRequest)
        ? m_requestedWindowOffset
        : ((m_targetKey == key) ? m_windowOffset : 0u);
    InspectTextPayload payload{};
    if (source.QueryTextData(rootUri, path, askOffset, kDefaultWindowBytes, payload, outPending)) {
        const bool preserveUnlock = (m_loaded && m_targetKey == key && m_editingUnlocked);
        ApplyPayload(keel::move(key), gen, payload, editMode);
        if (preserveUnlock && m_writable) {
            m_editingUnlocked = true;
        }
        return true;
    }
    return m_loaded && (m_targetKey == key);
}

bool InspectTextSession::LoadWindow(
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path,
    keel::u64 windowOffset,
    bool& outPending
) {
    outPending = false;
    m_requestedWindowOffset = windowOffset;
    m_hasPendingWindowRequest = true;
    InspectTextPayload payload{};
    if (source.QueryTextData(rootUri, path, windowOffset, kDefaultWindowBytes, payload, outPending)) {
        keel::String key = FormatInspectPathKey(rootUri, path);
        ApplyPayload(keel::move(key), source.Generation(), payload, InspectorEditMode::ReadOnly);
        return true;
    }
    return false;
}

bool InspectTextSession::Save(
    IInspectSource& source,
    keel::StringRef rootUri,
    keel::ArrayRef<InspectStep> path
) {
    if (!m_loaded || !IsSourceWritable()) {
        m_saveError = keel::String::from("Document is read-only");
        return false;
    }
    keel::String err{};
    const keel::StringRef utf8 = FlatUtf8();
    if (!source.CommitTextData(rootUri, path, utf8, m_encoding, m_eol, err)) {
        m_saveError = err.empty() ? keel::String::from("Failed to save document") : keel::move(err);
        return false;
    }
    m_cleanRevision = m_document.Revision();
    m_syncedGen = source.Generation();
    m_totalBytes = keel::as<keel::u64>(utf8.size());
    m_saveError.clear();
    return true;
}

void InspectTextSession::DiscardChanges() noexcept {
    m_loaded = false;
    m_syncedGen = 0u;
    m_saveError.clear();
}

bool InspectTextSession::ToggleMarkdownTask(keel::i32 taskIndex, bool checked) {
    if (!IsEditingEnabled() || taskIndex < 0) {
        return false;
    }
    const keel::usize lineCount = m_document.LineCount();
    char fenceChar = '\0';
    keel::usize fenceLen = 0u;
    keel::i32 seenTasks = 0;
    keel::String lineBuf{};

    for (keel::usize ln = 0u; ln < lineCount; ++ln) {
        m_document.ReadLine(ln, lineBuf);
        if (IsFenceLine(lineBuf.as_ref(), fenceChar, fenceLen)) {
            continue;
        }
        if (fenceLen > 0u) {
            continue;
        }
        const keel::usize col = FindTaskCheckboxColInLine(lineBuf.as_ref());
        if (col == keel::kInvalidIndex) {
            continue;
        }
        if (seenTasks == taskIndex) {
            const keel::usize globalOff = m_document.LineStartByte(ln) + col;
            const keel::StringRef rep = checked ? "x" : " ";
            m_document.ReplaceRange(globalOff, 1u, rep, globalOff, globalOff, globalOff + 1u, globalOff + 1u, true, false);
            return true;
        }
        ++seenTasks;
    }
    return false;
}

keel::StringRef InspectTextSession::FlatUtf8() const {
    const keel::u64 rev = m_document.Revision();
    if (m_flatCacheRev != rev) {
        m_document.ExtractText(m_flatCache);
        m_flatCacheRev = rev;
    }
    return m_flatCache.as_ref();
}

} // namespace guikit::inspector
