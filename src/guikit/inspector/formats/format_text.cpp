#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

namespace {

keel::u64 CountUtf8Lines(keel::StringRef s) noexcept {
    if (s.empty()) {
        return 0u;
    }
    keel::u64 count = 1u;
    for (keel::usize i = 0u; i < s.size(); ++i) {
        if (s[i] == '\n') {
            ++count;
        }
    }
    return count;
}

} // namespace

bool OpenTextOrMarkdownTarget(
    LoadedTarget& target,
    bool isMarkdown,
    const FileInspectSource::VirtualFileReader& virtualReader
) {
    keel::discard(isMarkdown);

    if (target.totalByteSize > kMaxEditableTextBytes && target.isDiskFile && !virtualReader) {
        // Huge (>32 MiB) disk file: inspect first 16 KiB only, never read full file into RAM
        InspectByteWindow sample{};
        if (!QueryTargetByteWindow(target, virtualReader, 0u, 16384u, sample)) {
            target.ok = false;
            target.errorMsg = keel::format("Cannot read '{}'", target.displayName.as_ref());
            return false;
        }
        target.textEnc = keel::detect_text_encoding(sample.bytes.as_ref());
        if (target.textEnc.encoding == keel::TextEncoding::Binary) {
            target.textEnc.encoding = keel::TextEncoding::Latin1;
        }
        target.ok = true;
        return true;
    }

    if (!EnsureAllTargetBytes(target, virtualReader)) {
        target.ok = false;
        target.errorMsg = keel::format("Cannot read '{}'", target.displayName.as_ref());
        return false;
    }

    target.textEnc = keel::detect_text_encoding(target.inMemoryBytes.as_ref());
    if (target.textEnc.encoding == keel::TextEncoding::Binary) {
        target.textEnc.encoding = keel::TextEncoding::Latin1;
    }
    target.textLineCount = 1u;
    for (keel::usize i = 0u; i < target.inMemoryBytes.size(); ++i) {
        if (target.inMemoryBytes[i] == '\n') {
            ++target.textLineCount;
        }
    }
    if (target.inMemoryBytes.empty()) {
        target.textLineCount = 0u;
    }
    target.ok = true;
    return true;
}

InspectNodeSnapshot ComputeTextOrMarkdownNode(
    const LoadedTarget& target,
    bool isMarkdown
) {
    InspectNodeSnapshot snap{};
    snap.ok = true;
    snap.kind = isMarkdown ? InspectNodeKind::Markdown : InspectNodeKind::Text;
    snap.title = target.displayName.clone();
    snap.formatBadge = isMarkdown
        ? keel::String::from("MD")
        : (!target.typeInfo.badge.empty() ? keel::String::from(target.typeInfo.badge) : keel::String::from("TEXT"));

    snap.viewMask = InspectViewMask::Text | InspectViewMask::Hex | InspectViewMask::Container;
    if (isMarkdown) {
        snap.viewMask |= InspectViewMask::Markdown;
    }

    const bool windowed = target.totalByteSize > kMaxEditableTextBytes;
    snap.text.encoding = target.textEnc.encoding;
    snap.text.eol = target.textEnc.eol;
    snap.text.hasBom = target.textEnc.bom_bytes > 0u;
    snap.text.writable = target.isDiskFile && !windowed;
    snap.text.isWindowed = windowed;
    snap.text.totalBytes = target.totalByteSize;
    snap.text.lineCount = target.textLineCount;
    snap.text.languageHint = isMarkdown
        ? keel::String::from("markdown")
        : target.displayName.clone();

    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);

    PushAttr(snap.attributes, "File", target.displayName.as_ref());
    PushAttr(snap.attributes, "Encoding", keel::text_encoding_name(snap.text.encoding));
    PushAttr(snap.attributes, "LineEndings", keel::eol_kind_name(snap.text.eol));
    PushAttr(snap.attributes, "SizeBytes", keel::format("{}", target.totalByteSize).as_ref());
    if (!windowed) {
        PushAttr(snap.attributes, "Lines", keel::format("{}", target.textLineCount).as_ref());
    }
    PushAttr(snap.attributes, "Writable", snap.text.writable ? "true" : "false");

    if (windowed) {
        snap.subtitle = keel::format(
            "{} ({}, read-only windowed)",
            FormatHumanBytes(target.totalByteSize).as_ref(),
            keel::text_encoding_name(snap.text.encoding)
        );
    } else {
        snap.subtitle = keel::format(
            "{} lines, {} ({} / {})",
            target.textLineCount,
            FormatHumanBytes(target.totalByteSize).as_ref(),
            keel::text_encoding_name(snap.text.encoding),
            keel::eol_kind_name(snap.text.eol)
        );
    }
    return snap;
}

bool QueryTargetTextData(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::u64 windowOffset,
    keel::u32 maxBytes,
    InspectTextPayload& outPayload
) {
    outPayload = InspectTextPayload{};
    const bool windowed = target.totalByteSize > kMaxEditableTextBytes;

    if (windowed) {
        InspectByteWindow win{};
        const keel::u32 ask = maxBytes > 0u ? maxBytes : (256u * 1024u);
        if (!QueryTargetByteWindow(target, virtualReader, windowOffset, ask, win)) {
            return false;
        }
        const keel::TextEncoding enc = (target.textEnc.encoding == keel::TextEncoding::Binary)
            ? keel::TextEncoding::Latin1
            : target.textEnc.encoding;
        auto dec = keel::decode_text_to_utf8(win.bytes.as_ref(), enc, true);
        if (!dec) {
            dec = keel::decode_text_to_utf8(win.bytes.as_ref(), keel::TextEncoding::Latin1, true);
            if (!dec) return false;
        }
        outPayload.utf8Text = keel::move(dec.value());
        outPayload.encoding = enc;
        outPayload.eol = target.textEnc.eol;
        outPayload.hasBom = target.textEnc.bom_bytes > 0u;
        outPayload.writable = false;
        outPayload.isWindowed = true;
        outPayload.windowOffset = windowOffset;
        outPayload.totalBytes = win.totalBytes;
        return true;
    }

    if (!EnsureAllTargetBytes(target, virtualReader)) {
        return false;
    }

    keel::TextEncodingInfo info = target.textEnc;
    auto dec = keel::decode_text_to_utf8_auto(target.inMemoryBytes.as_ref(), &info, true);
    if (!dec) {
        info.encoding = keel::TextEncoding::Latin1;
        dec = keel::decode_text_to_utf8(target.inMemoryBytes.as_ref(), keel::TextEncoding::Latin1, true);
        if (!dec) return false;
    }

    target.textEnc = info;
    target.textLineCount = CountUtf8Lines(dec.value().as_ref());

    outPayload.utf8Text = keel::move(dec.value());
    outPayload.encoding = info.encoding;
    outPayload.eol = (info.eol == keel::EolKind::Mixed) ? keel::EolKind::Lf : info.eol;
    outPayload.hasBom = info.bom_bytes > 0u;
    outPayload.writable = target.isDiskFile && !virtualReader;
    outPayload.isWindowed = false;
    outPayload.windowOffset = 0u;
    outPayload.totalBytes = keel::as<keel::u64>(target.inMemoryBytes.size());
    return true;
}

bool CommitTargetTextData(
    LoadedTarget& target,
    keel::StringRef utf8Text,
    keel::TextEncoding encoding,
    keel::EolKind eol,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::String& outError
) {
    if (!target.isDiskFile || virtualReader || target.diskPath.empty()) {
        outError = keel::String::from("Archive entries and virtual streams are read-only");
        return false;
    }
    if (encoding == keel::TextEncoding::Binary) {
        encoding = keel::TextEncoding::Utf8;
    }
    auto encRes = keel::encode_utf8_to_bytes(utf8Text, encoding, eol, true);
    if (!encRes) {
        outError = keel::String::from("Failed to encode document text");
        return false;
    }
    const keel::Error writeErr = keel::fs_write_file_atomic(target.diskPath.as_ref(), encRes.value().as_ref());
    if (writeErr.is_err()) {
        outError = keel::format("Failed to save '{}'", target.displayName.as_ref());
        return false;
    }

    target.inMemoryBytes = keel::move(encRes.value());
    target.hasFullBytesInMemory = true;
    target.totalByteSize = keel::as<keel::u64>(target.inMemoryBytes.size());
    target.textEnc = keel::detect_text_encoding(target.inMemoryBytes.as_ref());
    if (target.textEnc.encoding == keel::TextEncoding::Binary) {
        target.textEnc.encoding = encoding;
    }
    target.textLineCount = CountUtf8Lines(utf8Text);

    // Refresh structured DOM/Grid caches if the edited file is JSON, XML, or CSV!
    if (target.kind == DetectedFormat::Json) {
        keel::discard(OpenJsonTarget(target, virtualReader));
    } else if (target.kind == DetectedFormat::Xml) {
        keel::discard(OpenXmlTarget(target, virtualReader));
    } else if (target.kind == DetectedFormat::Csv) {
        keel::discard(OpenCsvTarget(target, virtualReader));
    }
    return true;
}

} // namespace guikit::inspector::detail
