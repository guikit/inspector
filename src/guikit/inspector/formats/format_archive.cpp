#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

namespace {

keel::String NormalizeArchiveRelPath(keel::StringRef raw) {
    keel::String out{};
    out.reserve(raw.size());
    bool prevSlash = true;
    for (keel::usize i = 0u; i < raw.size(); ++i) {
        const char c = (raw[i] == '\\') ? '/' : raw[i];
        if (c == '/') {
            if (!prevSlash) {
                out.push_back('/');
                prevSlash = true;
            }
        } else {
            out.push_back(c);
            prevSlash = false;
        }
    }
    while (!out.empty() && out.back() == '/') {
        out.pop_back();
    }
    return out;
}

keel::String JoinStepsPath(keel::ArrayRef<InspectStep> steps) {
    keel::String out{};
    for (keel::usize i = 0u; i < steps.size(); ++i) {
        if (steps[i].kind != InspectStepKind::Child || steps[i].name.empty()) {
            continue;
        }
        if (!out.empty()) {
            out.push_back('/');
        }
        out.append(steps[i].name.as_ref());
    }
    return out;
}

} // namespace

bool OpenArchiveTarget(LoadedTarget& target) {
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    auto res = (target.hasFullBytesInMemory)
        ? keel::archive::ArchiveReader::open(target.inMemoryBytes.as_ref(), target.displayName.as_ref())
        : keel::archive::ArchiveReader::open_file(target.diskPath.as_ref());
    if (!res) {
        target.ok = false;
        target.errorMsg = keel::format("Failed to open archive '{}'", target.displayName.as_ref());
        return false;
    }
    target.archiveReader = keel::move(res.value());
    target.ok = true;
    return true;
#else
    target.ok = false;
    target.errorMsg = keel::String::from("Archive support not compiled in");
    return false;
#endif
}

bool MatchArchiveFileEntryPrefix(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::usize& outEntryIndex,
    keel::String& outEntryPath
) {
    outConsumedSteps = 0u;
    outEntryIndex = 0u;
    outEntryPath.clear();

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    if (subPath.empty()) {
        return false;
    }
    const auto entries = target.archiveReader.entries();
    keel::String candidate{};
    for (keel::usize stepIdx = 0u; stepIdx < subPath.size(); ++stepIdx) {
        if (subPath[stepIdx].kind != InspectStepKind::Child || subPath[stepIdx].name.empty()) {
            return false;
        }
        if (!candidate.empty()) {
            candidate.push_back('/');
        }
        candidate.append(subPath[stepIdx].name.as_ref());

        for (keel::usize ei = 0u; ei < entries.size(); ++ei) {
            if (entries[ei].is_directory) {
                continue;
            }
            const keel::String normEntry = NormalizeArchiveRelPath(entries[ei].name.as_ref());
            if (normEntry == candidate) {
                outConsumedSteps = stepIdx + 1u;
                outEntryIndex = ei;
                outEntryPath = normEntry.clone();
                return true;
            }
        }
    }
#else
    keel::discard(target);
    keel::discard(subPath);
#endif
    return false;
}

InspectNodeSnapshot ComputeArchiveNode(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    const keel::String prefix = JoinStepsPath(subPath);
    const auto entries = target.archiveReader.entries();

    struct FolderAccum {
        keel::String name{};
        keel::u64 fileCount = 0u;
        keel::u64 totalUncompressed = 0u;
    };
    keel::Array<FolderAccum> folders{};

    auto addToFolder = [&](keel::StringRef folderName, keel::u64 fileBytes, bool isFile) {
        for (keel::usize i = 0u; i < folders.size(); ++i) {
            if (folders[i].name.as_ref() == folderName) {
                if (isFile) {
                    ++folders[i].fileCount;
                    folders[i].totalUncompressed += fileBytes;
                }
                return;
            }
        }
        FolderAccum fa{};
        fa.name = keel::String::from(folderName);
        if (isFile) {
            fa.fileCount = 1u;
            fa.totalUncompressed = fileBytes;
        }
        folders.push_back(keel::move(fa));
    };

    keel::Array<InspectChildItem> fileItems{};
    keel::u64 archiveTotalUncompressed = 0u;
    keel::u64 archiveTotalCompressed = 0u;
    keel::u64 archiveFileCount = 0u;

    for (keel::usize i = 0u; i < entries.size(); ++i) {
        const auto& e = entries[i];
        if (!e.is_directory) {
            ++archiveFileCount;
            archiveTotalUncompressed += e.uncompressed_size;
            archiveTotalCompressed += e.compressed_size;
        }

        const keel::String norm = NormalizeArchiveRelPath(e.name.as_ref());
        if (norm.empty()) {
            continue;
        }

        keel::StringRef rel = norm.as_ref();
        if (!prefix.empty()) {
            if (rel.size() <= prefix.size() ||
                rel.substr(0u, prefix.size()) != prefix.as_ref() ||
                rel[prefix.size()] != '/') {
                continue;
            }
            rel = rel.substr(prefix.size() + 1u);
        }
        if (rel.empty()) {
            continue;
        }

        const keel::usize slashPos = rel.find('/');
        if (slashPos != keel::StringRef::npos) {
            const keel::StringRef folderSeg = rel.substr(0u, slashPos);
            addToFolder(folderSeg, e.uncompressed_size, !e.is_directory);
        } else if (e.is_directory) {
            addToFolder(rel, 0u, false);
        } else {
            const keel::FileTypeInfo ft = keel::sniff_file_type(rel);
            InspectChildItem item{};
            item.name = keel::String::from(rel);
            item.step.kind = InspectStepKind::Child;
            item.step.name = keel::String::from(rel);
            item.kind = InspectNodeKind::Container;
            item.dtype = InspectDType::Opaque;
            item.typeLabel = keel::String::from(keel::file_format_name(ft.format));
            item.dimsLabel = e.compressed_size > 0u
                ? keel::format("({})", e.method_name)
                : keel::String::from(e.method_name);
            item.byteSize = e.uncompressed_size;
            if (e.has_crc32) {
                item.preview = keel::format(
                    "{} | CRC32 {:08X}",
                    ft.mime_type,
                    e.crc32
                );
            } else {
                item.preview = keel::String::from(ft.mime_type);
            }
            item.canDrill = true;
            fileItems.push_back(keel::move(item));
        }
    }

    if (!prefix.empty() && folders.empty() && fileItems.empty()) {
        snap.ok = false;
        snap.errorMsg = keel::format("Archive path '{}' not found", prefix.as_ref());
        return snap;
    }

    snap.ok = true;
    snap.kind = InspectNodeKind::Container;
    snap.title = prefix.empty() ? target.displayName.clone() : subPath.back().name.clone();
    snap.formatBadge = UpperBadge(target.archiveReader.format_name());
    snap.viewMask = InspectViewMask::Container;
    if (prefix.empty()) {
        snap.viewMask |= InspectViewMask::Hex;
        snap.binary.totalBytes = target.totalByteSize;
        snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    }

    for (keel::usize i = 0u; i < folders.size(); ++i) {
        InspectChildItem dirItem{};
        dirItem.name = keel::format("{}/", folders[i].name.as_ref());
        dirItem.step.kind = InspectStepKind::Child;
        dirItem.step.name = folders[i].name.clone();
        dirItem.kind = InspectNodeKind::Container;
        dirItem.dtype = InspectDType::Struct;
        dirItem.typeLabel = keel::String::from("Folder");
        dirItem.dimsLabel = keel::format("{} files", folders[i].fileCount);
        dirItem.byteSize = folders[i].totalUncompressed;
        dirItem.preview = keel::String::from("Archive directory");
        dirItem.canDrill = true;
        snap.children.push_back(keel::move(dirItem));
    }
    for (keel::usize i = 0u; i < fileItems.size(); ++i) {
        snap.children.push_back(keel::move(fileItems[i]));
    }

    if (prefix.empty()) {
        PushAttr(snap.attributes, "ArchiveFormat", target.archiveReader.format_name());
        PushAttr(snap.attributes, "TotalFiles", keel::format("{}", archiveFileCount).as_ref());
        PushAttr(snap.attributes, "UncompressedBytes", FormatHumanBytes(archiveTotalUncompressed).as_ref());
        if (target.totalByteSize > 0u) {
            PushAttr(snap.attributes, "ArchiveFileBytes", FormatHumanBytes(target.totalByteSize).as_ref());
        } else if (archiveTotalCompressed > 0u) {
            PushAttr(snap.attributes, "CompressedBytes", FormatHumanBytes(archiveTotalCompressed).as_ref());
        }
    }

    snap.subtitle = keel::format(
        "{} items ({} total files, {})",
        snap.children.size(),
        archiveFileCount,
        FormatHumanBytes(archiveTotalUncompressed).as_ref()
    );
    return snap;
#else
    keel::discard(target);
    keel::discard(subPath);
    snap.errorMsg = keel::String::from("Archive support unavailable");
    return snap;
#endif
}

} // namespace guikit::inspector::detail
