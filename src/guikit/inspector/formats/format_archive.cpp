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

#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
keel::u32 EnsureArchiveDirNode(ArchiveTreeIndex& idx, keel::StringRef dirPath) {
    if (dirPath.empty()) {
        return 0u;
    }
    if (const keel::u32* existing = idx.dirPathToNode.get(dirPath)) {
        return *existing;
    }

    keel::StringRef parentPath{};
    keel::StringRef leafName = dirPath;
    keel::usize lastSlash = keel::kInvalidIndex;
    for (keel::usize i = 0u; i < dirPath.size(); ++i) {
        if (dirPath[i] == '/') {
            lastSlash = i;
        }
    }
    if (lastSlash != keel::kInvalidIndex) {
        parentPath = dirPath.substr(0u, lastSlash);
        leafName = dirPath.substr(lastSlash + 1u);
    }

    const keel::u32 parentIdx = EnsureArchiveDirNode(idx, parentPath);
    const keel::u32 newIdx = keel::as<keel::u32>(idx.dirs.size());
    ArchiveDirNode node{};
    node.path = keel::String::from(dirPath);
    node.name = keel::String::from(leafName);
    idx.dirs.push_back(keel::move(node));
    idx.dirs[parentIdx].subDirs.push_back(newIdx);
    idx.dirPathToNode.put(keel::String::from(dirPath), newIdx);
    return newIdx;
}

void BuildArchiveTreeIndex(const keel::archive::ArchiveReader& reader, ArchiveTreeIndex& idx) {
    idx.dirs.clear();
    idx.dirPathToNode.clear();
    idx.filePathToEntry.clear();
    idx.totalFileCount = 0u;
    idx.totalUncompressedBytes = 0u;
    idx.totalCompressedBytes = 0u;

    const auto entries = reader.entries();
    idx.dirs.reserve((entries.size() / 4u) + 4u);
    idx.dirPathToNode.reserve((entries.size() / 4u) + 4u);
    idx.filePathToEntry.reserve(entries.size() + 4u);

    ArchiveDirNode rootNode{};
    idx.dirs.push_back(keel::move(rootNode));
    idx.dirPathToNode.put(keel::String{}, 0u);

    for (keel::usize ei = 0u; ei < entries.size(); ++ei) {
        const auto& e = entries[ei];
        const keel::String norm = NormalizeArchiveRelPath(e.name.as_ref());
        if (norm.empty()) {
            continue;
        }
        if (e.is_directory) {
            keel::discard(EnsureArchiveDirNode(idx, norm.as_ref()));
            continue;
        }

        ++idx.totalFileCount;
        idx.totalUncompressedBytes += e.uncompressed_size;
        idx.totalCompressedBytes += e.compressed_size;
        idx.filePathToEntry.put(norm.clone(), ei);

        keel::StringRef parentPath{};
        keel::usize lastSlash = keel::kInvalidIndex;
        for (keel::usize i = 0u; i < norm.size(); ++i) {
            if (norm[i] == '/') {
                lastSlash = i;
            }
        }
        if (lastSlash != keel::kInvalidIndex) {
            parentPath = norm.as_ref().substr(0u, lastSlash);
        }
        const keel::u32 dirIdx = EnsureArchiveDirNode(idx, parentPath);
        idx.dirs[dirIdx].files.push_back(ei);

        // Roll up recursive file count & uncompressed byte size across ancestor directories
        ++idx.dirs[0].recursiveFileCount;
        idx.dirs[0].recursiveUncompressedBytes += e.uncompressed_size;
        if (!parentPath.empty()) {
            keel::usize pos = 0u;
            while (pos < parentPath.size()) {
                keel::usize slash = pos;
                while (slash < parentPath.size() && parentPath[slash] != '/') {
                    ++slash;
                }
                const keel::StringRef prefixDir = parentPath.substr(0u, slash);
                if (const keel::u32* ancIdx = idx.dirPathToNode.get(prefixDir)) {
                    ++idx.dirs[*ancIdx].recursiveFileCount;
                    idx.dirs[*ancIdx].recursiveUncompressedBytes += e.uncompressed_size;
                }
                pos = slash + 1u;
            }
        }
    }
}
#endif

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
    BuildArchiveTreeIndex(target.archiveReader, target.archiveIndex);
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
    keel::String candidate{};
    for (keel::usize stepIdx = 0u; stepIdx < subPath.size(); ++stepIdx) {
        if (subPath[stepIdx].kind != InspectStepKind::Child || subPath[stepIdx].name.empty()) {
            return false;
        }
        if (!candidate.empty()) {
            candidate.push_back('/');
        }
        candidate.append(subPath[stepIdx].name.as_ref());

        if (const keel::usize* hit = target.archiveIndex.filePathToEntry.get(candidate.as_ref())) {
            outConsumedSteps = stepIdx + 1u;
            outEntryIndex = *hit;
            outEntryPath = keel::move(candidate);
            return true;
        }
    }
#else
    keel::discard(target);
    keel::discard(subPath);
#endif
    return false;
}

bool HasArchiveDirectoryPrefix(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    const keel::String prefix = JoinStepsPath(subPath);
    return target.archiveIndex.dirPathToNode.contains(prefix.as_ref());
#else
    keel::discard(target);
    keel::discard(subPath);
    return false;
#endif
}

InspectNodeSnapshot ComputeArchiveNode(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    const keel::String prefix = JoinStepsPath(subPath);
    const keel::u32* dirIdxPtr = target.archiveIndex.dirPathToNode.get(prefix.as_ref());
    if (!dirIdxPtr || *dirIdxPtr >= target.archiveIndex.dirs.size()) {
        snap.ok = false;
        snap.errorMsg = keel::format("Archive path '{}' not found", prefix.as_ref());
        return snap;
    }

    const ArchiveDirNode& dirNode = target.archiveIndex.dirs[*dirIdxPtr];
    const auto entries = target.archiveReader.entries();

    snap.ok = true;
    snap.kind = InspectNodeKind::Container;
    snap.title = prefix.empty() ? target.displayName.clone() : dirNode.name.clone();
    snap.formatBadge = UpperBadge(target.archiveReader.format_name());
    snap.viewMask = InspectViewMask::Container;
    if (prefix.empty()) {
        snap.viewMask |= InspectViewMask::Hex;
        snap.binary.totalBytes = target.totalByteSize;
        snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    }

    snap.children.reserve(dirNode.subDirs.size() + dirNode.files.size());
    for (keel::usize i = 0u; i < dirNode.subDirs.size(); ++i) {
        const ArchiveDirNode& childDir = target.archiveIndex.dirs[dirNode.subDirs[i]];
        InspectChildItem dirItem{};
        dirItem.name = keel::format("{}/", childDir.name.as_ref());
        dirItem.step.kind = InspectStepKind::Child;
        dirItem.step.name = childDir.name.clone();
        dirItem.kind = InspectNodeKind::Container;
        dirItem.dtype = InspectDType::Struct;
        dirItem.typeLabel = keel::String::from("Folder");
        dirItem.dimsLabel = keel::format("{} files", childDir.recursiveFileCount);
        dirItem.byteSize = childDir.recursiveUncompressedBytes;
        dirItem.preview = keel::String::from("Archive directory");
        dirItem.canDrill = true;
        snap.children.push_back(keel::move(dirItem));
    }

    for (keel::usize i = 0u; i < dirNode.files.size(); ++i) {
        const keel::usize ei = dirNode.files[i];
        if (ei >= entries.size()) {
            continue;
        }
        const auto& e = entries[ei];
        const keel::String norm = NormalizeArchiveRelPath(e.name.as_ref());
        const keel::StringRef leaf = keel::path_basename(norm.as_ref());
        const keel::StringRef dispName = leaf.empty() ? norm.as_ref() : leaf;
        const keel::FileTypeInfo ft = keel::sniff_file_type(dispName);

        InspectChildItem item{};
        item.name = keel::String::from(dispName);
        item.step.kind = InspectStepKind::Child;
        item.step.name = keel::String::from(dispName);
        item.kind = InspectNodeKind::Container;
        item.dtype = InspectDType::Opaque;
        item.typeLabel = keel::String::from(keel::file_format_name(ft.format));
        item.dimsLabel = e.compressed_size > 0u
            ? keel::format("({})", e.method_name)
            : keel::String::from(e.method_name);
        item.byteSize = e.uncompressed_size;
        if (e.has_crc32) {
            item.preview = keel::format("{} | CRC32 {:08X}", ft.mime_type, e.crc32);
        } else {
            item.preview = keel::String::from(ft.mime_type);
        }
        item.canDrill = true;
        snap.children.push_back(keel::move(item));
    }

    if (prefix.empty()) {
        PushAttr(snap.attributes, "ArchiveFormat", target.archiveReader.format_name());
        PushAttr(snap.attributes, "TotalFiles", keel::format("{}", target.archiveIndex.totalFileCount).as_ref());
        PushAttr(
            snap.attributes,
            "UncompressedBytes",
            FormatHumanBytes(target.archiveIndex.totalUncompressedBytes).as_ref()
        );
        if (target.totalByteSize > 0u) {
            PushAttr(snap.attributes, "ArchiveFileBytes", FormatHumanBytes(target.totalByteSize).as_ref());
        } else if (target.archiveIndex.totalCompressedBytes > 0u) {
            PushAttr(
                snap.attributes,
                "CompressedBytes",
                FormatHumanBytes(target.archiveIndex.totalCompressedBytes).as_ref()
            );
        }
    }

    snap.subtitle = keel::format(
        "{} items ({} files, {})",
        snap.children.size(),
        dirNode.recursiveFileCount,
        FormatHumanBytes(dirNode.recursiveUncompressedBytes).as_ref()
    );
    return snap;
#else
    keel::discard(target);
    keel::discard(subPath);
    snap.errorMsg = keel::String::from("Archive support unavailable");
    return snap;
#endif
}

bool ExtractArchiveSubtreeToDir(
    const LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::StringRef destDir,
    keel::String& outError
) {
#if defined(GUIKIT_INSPECTOR_HAS_ARCHIVE)
    if (destDir.empty()) {
        outError = keel::String::from("Destination directory is empty");
        return false;
    }
    const keel::String prefix = JoinStepsPath(subPath);
    if (!target.archiveIndex.dirPathToNode.contains(prefix.as_ref())) {
        outError = keel::format("Archive directory '{}' not found", prefix.as_ref());
        return false;
    }
    if (const keel::Error mkErr = keel::fs_create_dirs(destDir); mkErr.is_err()) {
        outError = keel::format("Cannot create destination directory '{}'", destDir);
        return false;
    }

    // Fast path for extracting full root archive directly via `ArchiveReader::extract_all_to_dir`
    if (prefix.empty()) {
        const keel::Error extErr = target.archiveReader.extract_all_to_dir(destDir);
        if (extErr.is_err()) {
            outError = keel::format("Failed to extract archive '{}'", target.displayName.as_ref());
            return false;
        }
        return true;
    }

    const auto entries = target.archiveReader.entries();
    keel::usize extractedCount = 0u;
    for (keel::usize ei = 0u; ei < entries.size(); ++ei) {
        const auto& e = entries[ei];
        const keel::String norm = NormalizeArchiveRelPath(e.name.as_ref());
        if (norm.size() <= prefix.size() ||
            norm.as_ref().substr(0u, prefix.size()) != prefix.as_ref() ||
            norm[prefix.size()] != '/') {
            continue;
        }
        const keel::StringRef rel = norm.as_ref().substr(prefix.size() + 1u);
        if (rel.empty()) {
            continue;
        }
        if (!keel::archive::is_safe_zip_path(rel)) {
            outError = keel::format("Blocked unsafe archive entry path '{}'", rel);
            return false;
        }
        const keel::String outPath = keel::path_join(destDir, rel);
        if (e.is_directory) {
            if (const keel::Error dErr = keel::fs_create_dirs(outPath.as_ref()); dErr.is_err()) {
                outError = keel::format("Cannot create folder '{}'", outPath.as_ref());
                return false;
            }
            continue;
        }
        const keel::StringRef parentDir = keel::path_dirname(outPath.as_ref());
        if (!parentDir.empty()) {
            if (const keel::Error pErr = keel::fs_create_dirs(parentDir); pErr.is_err()) {
                outError = keel::format("Cannot create folder '{}'", parentDir);
                return false;
            }
        }
        auto bytesRes = target.archiveReader.extract(ei);
        if (!bytesRes) {
            outError = keel::format("Failed to extract '{}'", rel);
            return false;
        }
        if (const keel::Error wErr = keel::fs_write_file_atomic(outPath.as_ref(), bytesRes.value().as_ref()); wErr.is_err()) {
            outError = keel::format("Failed to write '{}'", outPath.as_ref());
            return false;
        }
        ++extractedCount;
    }

    keel::discard(extractedCount);
    return true;
#else
    keel::discard(target);
    keel::discard(subPath);
    keel::discard(destDir);
    outError = keel::String::from("Archive support not compiled in");
    return false;
#endif
}

} // namespace guikit::inspector::detail
