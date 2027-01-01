#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"

namespace guikit::inspector::detail {

#if defined(GUIKIT_INSPECTOR_HAS_HDF5)

namespace {

InspectDType MapHdf5Datatype(const keel::hdf5::Datatype& dt, keel::String& outLabel) {
    using TC = keel::hdf5::TypeClass;
    switch (dt.kind) {
        case TC::FloatingPoint:
            if (dt.byte_size <= 4u) {
                outLabel = keel::String::from("float32");
                return InspectDType::Float32;
            }
            outLabel = keel::String::from("float64");
            return InspectDType::Float64;
        case TC::FixedPoint:
            if (dt.fixed.is_signed) {
                if (dt.byte_size == 1u) { outLabel = keel::String::from("int8"); return InspectDType::Int8; }
                if (dt.byte_size == 2u) { outLabel = keel::String::from("int16"); return InspectDType::Int16; }
                if (dt.byte_size == 4u) { outLabel = keel::String::from("int32"); return InspectDType::Int32; }
                outLabel = keel::String::from("int64");
                return InspectDType::Int64;
            } else {
                if (dt.byte_size == 1u) { outLabel = keel::String::from("uint8"); return InspectDType::UInt8; }
                if (dt.byte_size == 2u) { outLabel = keel::String::from("uint16"); return InspectDType::UInt16; }
                if (dt.byte_size == 4u) { outLabel = keel::String::from("uint32"); return InspectDType::UInt32; }
                outLabel = keel::String::from("uint64");
                return InspectDType::UInt64;
            }
        case TC::String:
            outLabel = dt.str.is_vlen ? keel::String::from("vlen_string")
                                      : keel::format("string[{}]", dt.byte_size);
            return InspectDType::String;
        case TC::VarLen:
            if (dt.str.is_vlen) {
                outLabel = keel::String::from("vlen_string");
                return InspectDType::String;
            }
            outLabel = keel::String::from("vlen_seq");
            return InspectDType::Opaque;
        case TC::Compound:
            outLabel = keel::format("compound({} fields)", dt.members.size());
            return InspectDType::Struct;
        case TC::Enum:
            outLabel = keel::String::from("enum");
            return InspectDType::Int32;
        default:
            outLabel = keel::format("opaque({} B)", dt.byte_size);
            return InspectDType::Opaque;
    }
}

template <typename Holder>
void CollectHdf5Attributes(const Holder& obj, keel::Array<InspectAttribute>& outAttrs) {
    auto namesRes = obj.list_attributes();
    if (!namesRes) {
        return;
    }
    const auto& names = namesRes.value();
    for (keel::usize i = 0u; i < names.size(); ++i) {
        auto attrRes = obj.open_attribute(names[i].as_ref());
        if (!attrRes) {
            continue;
        }
        const auto& attr = attrRes.value();
        keel::String dtLabel{};
        const InspectDType dtype = MapHdf5Datatype(attr.datatype(), dtLabel);
        InspectAttribute ia{};
        ia.key = names[i].clone();
        ia.vrText = keel::move(dtLabel);

        if (dtype == InspectDType::String) {
            if (auto sRes = attr.read_strings()) {
                keel::String joined{};
                for (keel::usize k = 0u; k < sRes.value().size() && k < 8u; ++k) {
                    if (k > 0u) joined.append(", ");
                    joined.append(sRes.value()[k].as_ref());
                }
                ia.valueText = keel::move(joined);
            }
        } else if (attr.datatype().is_numeric()) {
            const keel::usize n = keel::as<keel::usize>(attr.dataspace().extent_numel().value_or(0u));
            if (n > 0u && n <= 16u) {
                if (auto f64Bytes = attr.read_as(keel::hdf5::Datatype::float64())) {
                    const keel::usize count = f64Bytes.value().size() / sizeof(keel::f64);
                    const auto* vals = reinterpret_cast<const keel::f64*>(f64Bytes.value().data());
                    if (count == 1u) {
                        ia.valueText = FormatInspectNumber(vals[0]);
                    } else {
                        keel::String s = keel::String::from("[");
                        for (keel::usize k = 0u; k < count; ++k) {
                            if (k > 0u) s.append(", ");
                            s.append(FormatInspectNumber(vals[k]).as_ref());
                        }
                        s.push_back(']');
                        ia.valueText = keel::move(s);
                    }
                }
            } else {
                ia.valueText = keel::format("<{} elements>", n);
            }
        } else {
            ia.valueText = keel::format("<{} bytes>", attr.datatype().byte_size);
        }
        outAttrs.push_back(keel::move(ia));
    }
}

keel::String BuildHdf5RelPath(keel::ArrayRef<InspectStep> path) {
    keel::String out{};
    for (keel::usize i = 0u; i < path.size(); ++i) {
        if (i > 0u) out.push_back('/');
        out.append(path[i].name.as_ref());
    }
    return out;
}

} // namespace

#endif // GUIKIT_INSPECTOR_HAS_HDF5

bool OpenHdf5Target(LoadedTarget& target) {
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    auto h5Res = target.hasFullBytesInMemory
        ? keel::hdf5::File::open_bytes(target.inMemoryBytes.as_ref())
        : keel::hdf5::File::open(target.diskPath.as_ref());
    if (!h5Res) {
        target.ok = false;
        target.errorMsg = keel::String::from("Failed to open HDF5 container");
        return false;
    }
    target.h5File = keel::move(h5Res.value());
    target.ok = true;
    return true;
#else
    target.ok = false;
    target.errorMsg = keel::String::from("HDF5 support not compiled in");
    return false;
#endif
}

bool MatchHdf5ScalarStringPrefix(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    keel::usize& outConsumedSteps,
    keel::String& outDisplayName,
    keel::String& outUtf8,
    keel::Array<InspectAttribute>& outAttrs
) {
    outConsumedSteps = 0u;
    outDisplayName.clear();
    outUtf8.clear();
    outAttrs.clear();
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    if (subPath.empty()) {
        return false;
    }
    keel::String rel{};
    for (keel::usize i = 0u; i < subPath.size(); ++i) {
        if (subPath[i].kind != InspectStepKind::Child || subPath[i].name.empty()) {
            break;
        }
        if (i > 0u) rel.push_back('/');
        rel.append(subPath[i].name.as_ref());

        // Groups cannot be datasets; probe dataset only when `open_group` does not match
        if (auto gRes = target.h5File.open_group(rel.as_ref()); gRes && gRes.value().is_valid()) {
            continue;
        }
        auto dsRes = target.h5File.open_dataset(rel.as_ref());
        if (!dsRes) {
            return false;
        }
        auto dtRes = dsRes.value().datatype();
        auto spRes = dsRes.value().dataspace();
        if (!dtRes || !spRes) {
            return false;
        }
        keel::String dtLabel{};
        const InspectDType dtype = MapHdf5Datatype(dtRes.value(), dtLabel);
        const keel::u64 numel = spRes.value().extent_numel().value_or(0u);
        if (dtype != InspectDType::String || numel != 1u) {
            return false;
        }
        auto sRes = dsRes.value().read_all_strings();
        if (!sRes) {
            return false;
        }
        outConsumedSteps = i + 1u;
        outDisplayName = subPath[i].name.clone();
        if (!sRes.value().empty()) {
            outUtf8 = sRes.value()[0].clone();
        }
        CollectHdf5Attributes(dsRes.value(), outAttrs);
        return true;
    }
    return false;
#else
    keel::discard(target);
    keel::discard(subPath);
    return false;
#endif
}

InspectNodeSnapshot ComputeHdf5Node(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    const keel::String relPath = BuildHdf5RelPath(subPath);

    keel::Optional<keel::hdf5::Group> grpOpt{};
    if (subPath.empty()) {
        grpOpt = target.h5File.root();
    } else if (auto gRes = target.h5File.open_group(relPath.as_ref())) {
        grpOpt = keel::move(gRes.value());
    }

    if (grpOpt.has_value() && grpOpt.value().is_valid()) {
        const auto& grp = grpOpt.value();
        snap.ok = true;
        snap.kind = InspectNodeKind::Container;
        snap.title = subPath.empty() ? target.displayName.clone() : subPath.back().name.clone();
        snap.formatBadge = keel::String::from("HDF5");
        snap.viewMask = InspectViewMask::Container;
        if (subPath.empty()) {
            snap.viewMask |= InspectViewMask::Hex;
            snap.binary.totalBytes = target.totalByteSize;
            snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
        }

        CollectHdf5Attributes(grp, snap.attributes);
        if (auto linksRes = grp.list_links()) {
            const auto& links = linksRes.value();
            for (keel::usize i = 0u; i < links.size(); ++i) {
                const auto& lnk = links[i];
                InspectChildItem item{};
                item.name = lnk.name.clone();
                item.step.kind = InspectStepKind::Child;
                item.step.name = lnk.name.clone();

                auto oiRes = grp.child_object_info(lnk.name.as_ref());
                if (oiRes && oiRes.value().type == keel::hdf5::ObjectType::Group) {
                    item.kind = InspectNodeKind::Container;
                    item.dtype = InspectDType::Struct;
                    item.typeLabel = keel::String::from("Group");
                    if (auto subRes = grp.open_group(lnk.name.as_ref())) {
                        if (auto gi = subRes.value().info()) {
                            item.dimsLabel = keel::format("{} items", gi.value().num_links);
                        }
                    }
                } else if (oiRes && oiRes.value().type == keel::hdf5::ObjectType::Dataset) {
                    item.kind = InspectNodeKind::Tensor;
                    if (auto dsRes = grp.open_dataset(lnk.name.as_ref())) {
                        keel::u64 numel = 0u;
                        if (auto dtRes = dsRes.value().datatype()) {
                            item.dtype = MapHdf5Datatype(dtRes.value(), item.typeLabel);
                        }
                        if (auto spRes = dsRes.value().dataspace()) {
                            item.dimsLabel = FormatDimensionsText(spRes.value().dims());
                            numel = spRes.value().extent_numel().value_or(0u);
                        }
                        if (auto diRes = dsRes.value().info()) {
                            item.byteSize = diRes.value().allocated_bytes;
                        }
                        if (item.dtype == InspectDType::String && numel == 1u &&
                            item.byteSize <= 2ULL * 1024ULL * 1024ULL) {
                            item.kind = InspectNodeKind::Text;
                            if (auto sRes = dsRes.value().read_all_strings(); sRes && !sRes.value().empty()) {
                                item.preview = BuildSingleLineTextPreview(sRes.value()[0].as_ref());
                            }
                        }
                    }
                } else {
                    item.kind = InspectNodeKind::Container;
                    item.dtype = InspectDType::Opaque;
                    item.typeLabel = keel::String::from("Datatype/Link");
                    item.canDrill = false;
                }
                snap.children.push_back(keel::move(item));
            }
        }
        snap.subtitle = keel::format(
            "{} items, {} attributes",
            snap.children.size(),
            snap.attributes.size()
        );
        return snap;
    }

    auto dsRes = target.h5File.open_dataset(relPath.as_ref());
    if (!dsRes) {
        snap.errorMsg = keel::format("HDF5 object '{}' not found", relPath.as_ref());
        return snap;
    }
    const auto& ds = dsRes.value();
    auto dtRes = ds.datatype();
    auto spRes = ds.dataspace();
    if (!dtRes || !spRes) {
        snap.errorMsg = keel::String::from("Failed to read HDF5 dataset header");
        return snap;
    }

    snap.ok = true;
    snap.kind = InspectNodeKind::Tensor;
    snap.title = subPath.back().name.clone();
    snap.formatBadge = keel::String::from("HDF5");
    snap.viewMask = InspectViewMask::Tensor | InspectViewMask::Container;
    CollectHdf5Attributes(ds, snap.attributes);

    keel::String dtLabel{};
    snap.tensor.dtype = MapHdf5Datatype(dtRes.value(), dtLabel);
    snap.tensor.readOnly = true;
    const auto dsDims = spRes.value().dims();
    if (dsDims.empty()) {
        snap.tensor.dims.push_back(1u);
    } else {
        for (keel::usize d = 0u; d < dsDims.size(); ++d) {
            snap.tensor.dims.push_back(dsDims[d]);
        }
    }
    snap.subtitle = keel::format(
        "{} {}",
        FormatDimensionsText(snap.tensor.dims.as_ref()).as_ref(),
        dtLabel.as_ref()
    );

    if (dtRes.value().is_numeric()) {
        const keel::u64 n = snap.tensor.Numel();
        if (snap.tensor.dims.size() <= 2u && n >= 32u) {
            const keel::u64 r = snap.tensor.dims[0];
            const keel::u64 c = snap.tensor.dims.size() >= 2u ? snap.tensor.dims[1] : 1u;
            const bool rowFrames = r >= c;
            const keel::u64 frames = rowFrames ? r : c;
            const keel::u32 chs = keel::as<keel::u32>(rowFrames ? c : r);
            if (chs >= 1u && chs <= 16u && frames >= 32u) {
                snap.viewMask |= InspectViewMask::Signal;
                snap.signal.sampleRate = 1000.0;
                snap.signal.totalFrames = frames;
                snap.signal.channels = chs;
                snap.signal.bitsPerSample = dtRes.value().byte_size * 8u;
                snap.signal.durationSec = keel::as<keel::f64>(frames) / 1000.0;
                snap.signal.formatLabel = keel::String::from("HDF5 Signal");
            }
        }
        if ((snap.tensor.dims.size() == 2u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u) ||
            (snap.tensor.dims.size() == 3u && snap.tensor.dims[0] >= 4u && snap.tensor.dims[1] >= 4u &&
             (snap.tensor.dims[2] == 1u || snap.tensor.dims[2] == 3u || snap.tensor.dims[2] == 4u))) {
            snap.viewMask |= InspectViewMask::Image;
            snap.image.height = keel::as<keel::u32>(snap.tensor.dims[0]);
            snap.image.width = keel::as<keel::u32>(snap.tensor.dims[1]);
            snap.image.channels = snap.tensor.dims.size() == 3u ? keel::as<keel::u32>(snap.tensor.dims[2]) : 1u;
            snap.image.pageCount = 1u;
            snap.image.sampleFormat = ImageSampleFormat::Float32;
            snap.image.formatLabel = keel::String::from("HDF5 Image");
        }
    }
    return snap;
#else
    keel::discard(target);
    keel::discard(subPath);
    snap.errorMsg = keel::String::from("HDF5 support unavailable");
    return snap;
#endif
}

bool ComputeHdf5TensorTile(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath,
    const InspectSliceSpec& slice,
    keel::u64 startRow,
    keel::u64 startCol,
    keel::u32 rowCount,
    keel::u32 colCount,
    InspectTensorTile& outTile
) {
#if defined(GUIKIT_INSPECTOR_HAS_HDF5)
    const keel::String rel = BuildHdf5RelPath(subPath);
    auto dsRes = target.h5File.open_dataset(rel.as_ref());
    if (!dsRes) return false;
    auto dtRes = dsRes.value().datatype();
    auto spRes = dsRes.value().dataspace();
    if (!dtRes || !spRes) return false;

    keel::hdf5::Dataspace fileSpace = spRes.value().clone();
    keel::Array<keel::u64> dims{};
    if (fileSpace.dims().empty()) {
        dims.push_back(1u);
    } else {
        for (keel::usize d = 0u; d < fileSpace.dims().size(); ++d) {
            dims.push_back(fileSpace.dims()[d]);
        }
    }
    InspectSliceSpec norm = slice.Clone();
    norm.NormalizeForDims(dims.as_ref());
    const keel::u64 maxRows = norm.rowDim < dims.size() ? dims[norm.rowDim] : 1u;
    const keel::u64 maxCols = dims.size() == 1u
        ? (norm.colDim == 0u ? dims[0] : 1u)
        : (norm.colDim < dims.size() ? dims[norm.colDim] : 1u);
    if (startRow >= maxRows || startCol >= maxCols) {
        outTile = InspectTensorTile{};
        return true;
    }
    const keel::u32 rCnt = keel::as<keel::u32>((startRow + rowCount > maxRows) ? (maxRows - startRow) : rowCount);
    const keel::u32 cCnt = keel::as<keel::u32>((startCol + colCount > maxCols) ? (maxCols - startCol) : colCount);

    outTile = InspectTensorTile{};
    outTile.startRow = startRow;
    outTile.startCol = startCol;
    outTile.rowCount = rCnt;
    outTile.colCount = cCnt;
    const keel::usize total = keel::as<keel::usize>(rCnt) * cCnt;

    if (fileSpace.space_class() == keel::hdf5::SpaceClass::Scalar) {
        if (dtRes.value().is_numeric()) {
            auto bytesRes = dsRes.value().read_all(keel::hdf5::Datatype::float64());
            outTile.realValues.resize(1u);
            if (bytesRes && bytesRes.value().size() >= sizeof(keel::f64)) {
                outTile.realValues[0] = *reinterpret_cast<const keel::f64*>(bytesRes.value().data());
            }
            return true;
        }
        if (auto sRes = dsRes.value().read_all_strings()) {
            outTile.hasStrings = true;
            outTile.stringValues.resize(1u);
            if (!sRes.value().empty()) {
                outTile.stringValues[0] = sRes.value()[0].clone();
            }
            return true;
        }
        return false;
    }

    const keel::usize rank = fileSpace.rank();
    keel::Array<keel::u64> hsStart{};
    keel::Array<keel::u64> hsStride{};
    keel::Array<keel::u64> hsCount{};
    hsStart.resize(rank);
    hsStride.resize(rank);
    hsCount.resize(rank);
    for (keel::usize d = 0u; d < rank; ++d) {
        hsStride[d] = 1u;
        if (d == norm.rowDim) {
            hsStart[d] = startRow;
            hsCount[d] = rCnt;
        } else if (d == norm.colDim) {
            hsStart[d] = startCol;
            hsCount[d] = cCnt;
        } else {
            hsStart[d] = d < norm.fixedIndices.size() ? norm.fixedIndices[d] : 0u;
            hsCount[d] = 1u;
        }
    }
    if (!fileSpace.select_hyperslab(
            keel::hdf5::SelectOp::Set,
            hsStart.as_ref(),
            hsStride.as_ref(),
            hsCount.as_ref()
        )) {
        return false;
    }

    const bool rowBeforeCol = (rank == 1u) || (norm.rowDim < norm.colDim);
    if (dtRes.value().is_numeric()) {
        const keel::u64 memDims[1] = {keel::as<keel::u64>(total)};
        auto memSpaceRes = keel::hdf5::Dataspace::simple(keel::ArrayRef<keel::u64>(memDims, 1u));
        if (!memSpaceRes) return false;
        keel::Array<keel::f64> rawBuf{};
        rawBuf.resize(total);
        keel::MutByteRef rawBytes(
            reinterpret_cast<keel::u8*>(rawBuf.data()),
            total * sizeof(keel::f64)
        );
        if (!dsRes.value().read(
                keel::hdf5::Datatype::float64(),
                memSpaceRes.value(),
                fileSpace,
                rawBytes
            )) {
            return false;
        }
        outTile.realValues.resize(total);
        if (rowBeforeCol) {
            outTile.realValues = keel::move(rawBuf);
        } else {
            for (keel::u32 r = 0u; r < rCnt; ++r) {
                for (keel::u32 c = 0u; c < cCnt; ++c) {
                    outTile.realValues[keel::as<keel::usize>(r) * cCnt + c] =
                        rawBuf[keel::as<keel::usize>(c) * rCnt + r];
                }
            }
        }
        return true;
    }

    if (dtRes.value().is_vlen_string() || dtRes.value().is_fixed_string()) {
        auto strRes = dsRes.value().read_strings(fileSpace);
        if (!strRes) return false;
        outTile.hasStrings = true;
        outTile.stringValues.resize(total);
        for (keel::u32 r = 0u; r < rCnt; ++r) {
            for (keel::u32 c = 0u; c < cCnt; ++c) {
                const keel::usize srcIdx = rowBeforeCol
                    ? (keel::as<keel::usize>(r) * cCnt + c)
                    : (keel::as<keel::usize>(c) * rCnt + r);
                if (srcIdx < strRes.value().size()) {
                    outTile.stringValues[keel::as<keel::usize>(r) * cCnt + c] =
                        strRes.value()[srcIdx].clone();
                }
            }
        }
        return true;
    }
    return false;
#else
    keel::discard(target);
    keel::discard(subPath);
    keel::discard(slice);
    keel::discard(startRow);
    keel::discard(startCol);
    keel::discard(rowCount);
    keel::discard(colCount);
    keel::discard(outTile);
    return false;
#endif
}

} // namespace guikit::inspector::detail
