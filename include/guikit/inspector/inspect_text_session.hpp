#pragma once

#include "guikit/inspector/inspect_source.hpp"
#include "guikit/inspector/inspect_types.hpp"
#include "guikit/text/text_document.hpp"
#include "keel/core.h"
#include "keel/encoding.h"
#include "keel/ref.h"
#include "keel/string.h"

namespace guikit::inspector {

/// Shared text editing & preview document model shared by `TextInspector` and `MarkdownInspector`
/// inside `DataInspector`. Preserves Undo/Redo history, unsaved edits, encoding, and EOL style
/// seamlessly when switching between `Markdown` (`Preview` / `Split` / `Source`) and `Text` views.
class InspectTextSession {
public:
    static constexpr keel::u32 kDefaultWindowBytes = 256u * 1024u;

    InspectTextSession() = default;
    ~InspectTextSession() noexcept = default;

    InspectTextSession(const InspectTextSession&) = delete;
    InspectTextSession& operator=(const InspectTextSession&) = delete;

    void Reset() noexcept;

    /// Synchronizes the session with `source` for `(rootUri, path)` if not yet loaded or if clean and `source.Generation()` advanced.
    /// Returns true when the text document is ready to render; sets `outPending = true` while async load is in flight.
    bool EnsureLoaded(
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        const InspectTextMeta& meta,
        InspectorEditMode editMode,
        bool& outPending
    );

    /// Loads a `QueryTextData` window starting at `windowOffset` for huge (`isWindowed`) read-only files.
    bool LoadWindow(
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path,
        keel::u64 windowOffset,
        bool& outPending
    );

    /// Commits the current `TextDocument` to `source.CommitTextData(...)`, resetting `IsDirty()` on success.
    bool Save(
        IInspectSource& source,
        keel::StringRef rootUri,
        keel::ArrayRef<InspectStep> path
    );

    /// Discards unsaved edits and reloads clean content from `source` on the next frame.
    void DiscardChanges() noexcept;

    /// Toggles the `taskIndex`-th GFM `- [ ]` / `- [x]` checkbox inside `Document()` as an undoable edit.
    bool ToggleMarkdownTask(keel::i32 taskIndex, bool checked);

    [[nodiscard]] bool IsLoaded() const noexcept { return m_loaded; }
    [[nodiscard]] bool IsWindowed() const noexcept { return m_isWindowed; }
    [[nodiscard]] bool IsSourceWritable() const noexcept { return m_writable && !m_isWindowed; }
    [[nodiscard]] bool IsEditingEnabled() const noexcept { return IsSourceWritable() && m_editingUnlocked; }
    void SetEditingEnabled(bool enabled) noexcept {
        if (IsSourceWritable()) {
            m_editingUnlocked = enabled;
        }
    }

    [[nodiscard]] bool IsDirty() const noexcept {
        return m_loaded && !m_isWindowed && m_document.Revision() != m_cleanRevision;
    }

    [[nodiscard]] TextDocument& Document() noexcept { return m_document; }
    [[nodiscard]] const TextDocument& Document() const noexcept { return m_document; }

    /// Returns a `Revision()`-cached flat UTF-8 view of `Document()` (re-extracted only when `Document().Revision()` changes).
    [[nodiscard]] keel::StringRef FlatUtf8() const;

    [[nodiscard]] keel::TextEncoding Encoding() const noexcept { return m_encoding; }
    void SetEncoding(keel::TextEncoding enc) noexcept { m_encoding = enc; }

    [[nodiscard]] keel::EolKind Eol() const noexcept { return m_eol; }
    void SetEol(keel::EolKind eol) noexcept { m_eol = eol; }

    [[nodiscard]] keel::u64 WindowOffset() const noexcept { return m_windowOffset; }
    [[nodiscard]] keel::u64 RequestedWindowOffset() const noexcept {
        return m_hasPendingWindowRequest ? m_requestedWindowOffset : m_windowOffset;
    }
    [[nodiscard]] keel::u64 TotalBytes() const noexcept {
        return m_isWindowed ? m_totalBytes : keel::as<keel::u64>(m_document.ByteLength());
    }
    [[nodiscard]] keel::StringRef SaveError() const noexcept { return m_saveError.as_ref(); }
    void ClearSaveError() noexcept { m_saveError.clear(); }

private:
    void ApplyPayload(
        keel::String key,
        keel::u64 sourceGen,
        const InspectTextPayload& payload,
        InspectorEditMode editMode
    );

    TextDocument m_document{};
    keel::String m_targetKey{};
    keel::u64 m_syncedGen = 0u;
    keel::u64 m_cleanRevision = 0u;
    keel::TextEncoding m_encoding = keel::TextEncoding::Utf8;
    keel::EolKind m_eol = keel::EolKind::Lf;
    bool m_hasBom = false;
    bool m_writable = false;
    bool m_isWindowed = false;
    bool m_loaded = false;
    bool m_editingUnlocked = false;
    bool m_hasPendingWindowRequest = false;
    keel::u64 m_windowOffset = 0u;
    keel::u64 m_requestedWindowOffset = 0u;
    keel::u64 m_totalBytes = 0u;
    keel::String m_saveError{};

    mutable keel::u64 m_flatCacheRev = 0xFFFFFFFFFFFFFFFFULL;
    mutable keel::String m_flatCache{};
};

} // namespace guikit::inspector
