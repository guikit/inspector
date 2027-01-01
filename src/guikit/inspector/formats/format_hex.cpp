#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

bool OpenBinaryTarget(LoadedTarget& target) {
    target.ok = true;
    return true;
}

InspectNodeSnapshot ComputeBinaryNode(const LoadedTarget& target) {
    InspectNodeSnapshot snap{};
    snap.ok = true;
    snap.kind = InspectNodeKind::Binary;
    snap.title = target.displayName.clone();
    snap.formatBadge = !target.typeInfo.badge.empty()
        ? keel::String::from(target.typeInfo.badge)
        : keel::String::from("BIN");
    snap.viewMask = InspectViewMask::Hex | InspectViewMask::Container;
    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    snap.subtitle = keel::format(
        "{} ({})",
        FormatHumanBytes(target.totalByteSize).as_ref(),
        keel::file_format_name(target.typeInfo.format)
    );

    PushAttr(snap.attributes, "File", target.displayName.as_ref());
    PushAttr(snap.attributes, "Category", keel::file_category_name(target.typeInfo.category));
    PushAttr(snap.attributes, "Format", keel::file_format_name(target.typeInfo.format));
    PushAttr(snap.attributes, "MimeType", target.typeInfo.mime_type);
    PushAttr(snap.attributes, "SizeBytes", keel::format("{}", target.totalByteSize).as_ref());
    return snap;
}

bool QueryTargetByteWindow(
    LoadedTarget& target,
    const FileInspectSource::VirtualFileReader& virtualReader,
    keel::u64 offset,
    keel::u32 length,
    InspectByteWindow& outWindow
) {
    outWindow = InspectByteWindow{};

    if (target.hasFullBytesInMemory) {
        outWindow.totalBytes = keel::as<keel::u64>(target.inMemoryBytes.size());
        outWindow.offset = offset;
        if (offset >= outWindow.totalBytes || length == 0u) {
            return true;
        }
        const keel::u64 avail = outWindow.totalBytes - offset;
        const keel::usize take = keel::as<keel::usize>(avail < length ? avail : length);
        outWindow.bytes.resize(take);
        keel::mem_copy(
            outWindow.bytes.data(),
            target.inMemoryBytes.data() + keel::as<keel::usize>(offset),
            take
        );
        return true;
    }

    if (target.isDiskFile && !virtualReader) {
        auto frRes = keel::FileReader::open(target.diskPath.as_ref());
        if (!frRes) {
            return false;
        }
        const keel::u64 fileSize = frRes.value().size();
        target.totalByteSize = fileSize;
        outWindow.totalBytes = fileSize;
        outWindow.offset = offset;
        if (offset >= fileSize || length == 0u) {
            return true;
        }
        const keel::u64 avail = fileSize - offset;
        const keel::usize ask = keel::as<keel::usize>(avail < length ? avail : length);
        outWindow.bytes.resize(ask);
        auto readRes = frRes.value().read_at(offset, keel::MutByteRef(outWindow.bytes.data(), ask));
        if (!readRes) {
            return false;
        }
        if (readRes.value() < ask) {
            outWindow.bytes.resize(readRes.value());
        }
        return true;
    }

    if (!EnsureAllTargetBytes(target, virtualReader)) {
        return false;
    }
    return QueryTargetByteWindow(target, virtualReader, offset, length, outWindow);
}

} // namespace guikit::inspector::detail
