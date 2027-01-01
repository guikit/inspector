#include "guikit/inspector/formats/format_common.hpp"

#include "keel/format.h"
#include "keel/math.h"

namespace guikit::inspector::detail {

#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)

namespace {

guikit::Color ToPlotColor(const keel::figfile::FigColor& c, keel::u8 alpha = 255u) noexcept {
    return guikit::Color{c.r_u8(), c.g_u8(), c.b_u8(), alpha};
}

guikit::plot::LineStyle MapFigLineStyle(keel::StringRef s) noexcept {
    if (s == "none" || s == "None" || s == "NONE") return guikit::plot::LineStyle::None;
    if (s == "--") return guikit::plot::LineStyle::Dashed;
    if (s == ":") return guikit::plot::LineStyle::Dotted;
    if (s == "-.") return guikit::plot::LineStyle::DashDot;
    return guikit::plot::LineStyle::Solid;
}

keel::Array<keel::f64> ColMajorToRowMajor(
    keel::ArrayRef<keel::f64> cm,
    keel::usize rows,
    keel::usize cols
) {
    keel::Array<keel::f64> rm{};
    if (rows == 0u || cols == 0u || cm.size() < rows * cols) {
        return rm;
    }
    rm.resize(rows * cols);
    for (keel::usize r = 0u; r < rows; ++r) {
        for (keel::usize c = 0u; c < cols; ++c) {
            rm[r * cols + c] = cm[r + c * rows];
        }
    }
    return rm;
}

void PopulatePlotSeries(guikit::plot::AxesDocument& dstAx, const keel::figfile::FigSeries& fs) {
    using FK = keel::figfile::FigSeriesKind;
    guikit::plot::SeriesDocument* added = nullptr;

    switch (fs.kind) {
        case FK::Line:
            if (!fs.z.empty() && fs.z.size() == fs.x.size() && fs.z.size() == fs.y.size()) {
                added = &dstAx.AddPlot3(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.z.as_ref());
            } else {
                added = &dstAx.AddLine(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref());
            }
            break;

        case FK::Scatter:
            if (!fs.z.empty() && fs.z.size() == fs.x.size() && fs.z.size() == fs.y.size()) {
                added = &dstAx.AddScatter3(
                    fs.label.as_ref(),
                    fs.x.as_ref(),
                    fs.y.as_ref(),
                    fs.z.as_ref(),
                    fs.sizes.as_ref(),
                    fs.cdata.as_ref(),
                    keel::as<keel::f32>(fs.marker_size)
                );
            } else {
                added = &dstAx.AddScatter(
                    fs.label.as_ref(),
                    fs.x.as_ref(),
                    fs.y.as_ref(),
                    fs.sizes.as_ref(),
                    fs.cdata.as_ref(),
                    keel::as<keel::f32>(fs.marker_size)
                );
            }
            break;

        case FK::Bar:
            if (fs.bar_horizontal) {
                added = &dstAx.AddBarH(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.bar_width);
            } else {
                added = &dstAx.AddBar(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.bar_width);
            }
            if (added) {
                added->barStacked = fs.bar_stacked;
            }
            break;

        case FK::Area:
            added = &dstAx.AddArea(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref());
            break;

        case FK::Stair:
            added = &dstAx.AddStairs(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref());
            break;

        case FK::Stem:
            if (!fs.z.empty() && fs.z.size() == fs.x.size()) {
                added = &dstAx.AddStem3(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.z.as_ref());
            } else {
                added = &dstAx.AddStem(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref());
            }
            break;

        case FK::ErrorBar:
            added = &dstAx.AddErrorBar(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.u.as_ref(), fs.v.as_ref());
            break;

        case FK::Histogram:
            added = &dstAx.AddBar(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), 0.96);
            break;

        case FK::Surface:
        case FK::Mesh: {
            const keel::usize rows = fs.grid_rows;
            const keel::usize cols = fs.grid_cols;
            keel::Array<keel::f64> zRm = ColMajorToRowMajor(fs.z.as_ref(), rows, cols);
            if (!zRm.empty()) {
                keel::Array<keel::f64> xv{};
                keel::Array<keel::f64> yv{};
                if (fs.x.size() == cols) {
                    xv = fs.x.clone();
                } else if (fs.x.size() == rows * cols) {
                    for (keel::usize c = 0u; c < cols; ++c) xv.push_back(fs.x[c * rows]);
                } else {
                    for (keel::usize c = 0u; c < cols; ++c) xv.push_back(keel::as<keel::f64>(c + 1u));
                }
                if (fs.y.size() == rows) {
                    yv = fs.y.clone();
                } else if (fs.y.size() == rows * cols) {
                    for (keel::usize r = 0u; r < rows; ++r) yv.push_back(fs.y[r]);
                } else {
                    for (keel::usize r = 0u; r < rows; ++r) yv.push_back(keel::as<keel::f64>(r + 1u));
                }
                if (fs.kind == FK::Mesh) {
                    added = &dstAx.AddMesh(
                        xv.as_ref(), yv.as_ref(), zRm.as_ref(),
                        keel::as<keel::u32>(rows), keel::as<keel::u32>(cols)
                    );
                } else {
                    added = &dstAx.AddSurface(
                        xv.as_ref(), yv.as_ref(), zRm.as_ref(),
                        keel::as<keel::u32>(rows), keel::as<keel::u32>(cols)
                    );
                }
            }
            break;
        }

        case FK::Contour: {
            const keel::usize rows = fs.grid_rows;
            const keel::usize cols = fs.grid_cols;
            const auto& zSrc = !fs.z.empty() ? fs.z : fs.cdata;
            keel::Array<keel::f64> zRm = ColMajorToRowMajor(zSrc.as_ref(), rows, cols);
            if (!zRm.empty()) {
                if (fs.contour_filled) {
                    added = &dstAx.AddContourf(
                        fs.x.as_ref(), fs.y.as_ref(), zRm.as_ref(),
                        keel::as<keel::u32>(rows), keel::as<keel::u32>(cols)
                    );
                } else {
                    added = &dstAx.AddContour(
                        fs.x.as_ref(), fs.y.as_ref(), zRm.as_ref(),
                        keel::as<keel::u32>(rows), keel::as<keel::u32>(cols)
                    );
                }
            }
            break;
        }

        case FK::Image:
            if (fs.grid_rows > 0u && fs.grid_cols > 0u && !fs.cdata.empty()) {
                keel::Array<keel::f64> cRm = ColMajorToRowMajor(fs.cdata.as_ref(), fs.grid_rows, fs.grid_cols);
                added = &dstAx.AddImageIndexed(
                    cRm.as_ref(),
                    keel::as<keel::u32>(fs.grid_rows),
                    keel::as<keel::u32>(fs.grid_cols),
                    fs.x.as_ref(),
                    fs.y.as_ref()
                );
            } else if (fs.image_rows > 0u && fs.image_cols > 0u && !fs.image_rgb.empty()) {
                added = &dstAx.AddImageRgb(
                    fs.image_rgb.as_ref(),
                    keel::as<keel::u32>(fs.image_rows),
                    keel::as<keel::u32>(fs.image_cols),
                    fs.x.as_ref(),
                    fs.y.as_ref()
                );
            }
            break;

        case FK::Patch:
            added = &dstAx.AddPatch(
                fs.label.as_ref(),
                fs.x.as_ref(),
                fs.y.as_ref(),
                fs.has_face_color ? ToPlotColor(fs.face_color) : ToPlotColor(fs.color),
                keel::as<keel::f32>(fs.face_alpha),
                true
            );
            break;

        case FK::Quiver:
            added = &dstAx.AddQuiver(fs.label.as_ref(), fs.x.as_ref(), fs.y.as_ref(), fs.u.as_ref(), fs.v.as_ref());
            break;

        case FK::Text:
            if (!fs.text_string.empty()) {
                const keel::f64 tx = fs.x.empty() ? 0.0 : fs.x[0];
                const keel::f64 ty = fs.y.empty() ? 0.0 : fs.y[0];
                if (!fs.z.empty()) {
                    added = &dstAx.AddText3(tx, ty, fs.z[0], fs.text_string.as_ref(), ToPlotColor(fs.color));
                } else {
                    added = &dstAx.AddText(tx, ty, fs.text_string.as_ref(), ToPlotColor(fs.color));
                }
            }
            break;
    }

    if (!added) {
        return;
    }
    added->visible = fs.visible;
    added->rightYAxis = fs.right_y_axis;
    if (fs.series_index >= 1) {
        added->seriesIndex = fs.series_index;
    }
    if (!fs.label.empty()) {
        added->label = fs.label.clone();
    }
    if (fs.has_color) {
        added->color = ToPlotColor(fs.color);
    }
    if (fs.has_face_color) {
        added->faceColor = ToPlotColor(fs.face_color);
        added->faceMode = guikit::plot::ColorMode::Fixed;
    }
    if (fs.has_edge_color) {
        added->edgeColor = ToPlotColor(fs.edge_color);
    }
    if (!fs.line_style.empty()) {
        added->lineStyle = MapFigLineStyle(fs.line_style.as_ref());
    }
    if (!fs.marker.empty() && fs.marker.as_ref() != "none") {
        added->marker = fs.marker.clone();
    }
    added->lineWidth = keel::as<keel::f32>(fs.line_width);
    added->markerSize = keel::as<keel::f32>(fs.marker_size);
    added->faceAlpha = keel::as<keel::f32>(fs.face_alpha);
}

guikit::plot::FigureDocument ConvertFigToPlotDoc(const keel::figfile::FigFigure& ff, keel::i32 fallbackIdx) {
    guikit::plot::FigureDocument doc{};
    doc.figNodeId = fallbackIdx;
    doc.figNumber = ff.number > 0 ? ff.number : fallbackIdx;
    doc.name = ff.name.clone();
    doc.displayTitle = !ff.name.empty()
        ? ff.name.clone()
        : keel::format("Figure {}", doc.figNumber);
    if (ff.has_bg_color) {
        doc.bgColor = ToPlotColor(ff.bg_color);
    }
    if (!ff.super_title.empty()) {
        doc.superTitle = ff.super_title.clone();
        doc.superTitleVisible = true;
    }

    for (keel::usize ai = 0u; ai < ff.axes.size(); ++ai) {
        const auto& fa = ff.axes[ai];
        guikit::plot::AxesDocument& ax = doc.AddAxes(fa.title.as_ref());
        ax.visible = fa.visible;
        ax.polar = fa.is_polar;
        ax.is3D = fa.is_3d;
        ax.yyEnabled = fa.yy_enabled;
        ax.boxOn = fa.box_on;
        ax.xGrid = fa.x_grid;
        ax.yGrid = fa.y_grid;
        ax.zGrid = fa.z_grid;
        ax.xLog = fa.x_log;
        ax.yLog = fa.y_log;
        ax.y2Log = fa.y2_log;
        ax.zLog = fa.z_log;
        ax.xReverse = fa.x_reverse;
        ax.yReverse = fa.y_reverse;
        ax.legendVisible = fa.legend_visible;
        ax.colorbarVisible = fa.colorbar_visible;
        ax.xLabel = fa.xlabel.clone();
        ax.yLabel = fa.ylabel.clone();
        ax.yLabel2 = fa.y2label.clone();
        ax.zLabel = fa.zlabel.clone();
        const auto& cmapRgb = !fa.colormap_rgb.empty() ? fa.colormap_rgb : ff.colormap_rgb;
        const keel::StringRef inferredName = !fa.colormap_name.empty()
            ? fa.colormap_name.as_ref()
            : ff.colormap_name.as_ref();
        if (cmapRgb.size() >= 6u && (cmapRgb.size() % 3u) == 0u) {
            const keel::usize nColors = cmapRgb.size() / 3u;
            keel::Array<guikit::Color> lut{};
            lut.reserve(nColors);
            for (keel::usize ci = 0u; ci < nColors; ++ci) {
                const keel::figfile::FigColor fc{
                    cmapRgb[ci * 3u],
                    cmapRgb[ci * 3u + 1u],
                    cmapRgb[ci * 3u + 2u]
                };
                lut.push_back(ToPlotColor(fc));
            }
            ax.SetColormapLut(lut.as_ref(), inferredName);
        } else if (!inferredName.empty()) {
            ax.SetColormap(inferredName);
        }
        if (fa.has_y_left_color) {
            ax.hasYLeftColor = true;
            ax.yLeftColor = ToPlotColor(fa.y_left_color);
        }
        if (fa.has_y_right_color) {
            ax.hasYRightColor = true;
            ax.yRightColor = ToPlotColor(fa.y_right_color);
        }
        ax.posLeft = fa.position_norm[0];
        ax.posBottom = fa.position_norm[1];
        ax.posWidth = fa.position_norm[2];
        ax.posHeight = fa.position_norm[3];
        if (fa.has_xlim) ax.SetXLim(fa.xlim[0], fa.xlim[1]);
        if (fa.has_ylim) ax.SetYLim(fa.ylim[0], fa.ylim[1]);
        if (fa.has_y2lim) ax.SetY2Lim(fa.y2lim[0], fa.y2lim[1]);
        if (fa.has_zlim) ax.SetZLim(fa.zlim[0], fa.zlim[1]);
        if (fa.has_clim) ax.SetCLim(fa.clim[0], fa.clim[1]);
        if (fa.is_3d) ax.SetView3D(fa.azimuth_deg, fa.elevation_deg);

        for (keel::usize si = 0u; si < fa.series.size(); ++si) {
            PopulatePlotSeries(ax, fa.series[si]);
        }
        ax.CaptureBaselineIfNeeded();
    }

    for (keel::usize i = 0u; i < ff.annotations.size(); ++i) {
        const auto& ann = ff.annotations[i];
        auto& dst = doc.AddAnnotation(
            ann.shape_type.as_ref(),
            ann.x[0],
            ann.y[0],
            ann.x[1],
            ann.y[1],
            ann.text.as_ref()
        );
        dst.color = ToPlotColor(ann.color);
    }

    doc.CaptureBaselineIfNeeded();
    return doc;
}

} // namespace

#endif // GUIKIT_INSPECTOR_HAS_FIGFILE

bool OpenFigTarget(LoadedTarget& target, const FileInspectSource::VirtualFileReader& virtualReader) {
#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
    keel::figfile::FigReadOptions fopts{};
    fopts.retain_raw_nodes = false;

    auto res = (target.hasFullBytesInMemory || !target.isDiskFile || virtualReader)
        ? (EnsureAllTargetBytes(target, virtualReader)
               ? keel::figfile::decode_fig(target.inMemoryBytes.as_ref(), fopts)
               : keel::Result<keel::figfile::FigDocument>(keel::Error(keel::ErrorCode::IoError)))
        : keel::figfile::read_fig_file(target.diskPath.as_ref(), fopts);

    if (!res) {
        target.ok = false;
        target.errorMsg = keel::format("Failed to decode MATLAB .fig file '{}'", target.displayName.as_ref());
        return false;
    }

    const auto& fdoc = res.value();
    target.figDocs.clear();
    keel::u32 totalAxes = 0u;
    keel::u32 totalSeries = 0u;
    bool any3d = false;
    for (keel::usize i = 0u; i < fdoc.figures.size(); ++i) {
        totalAxes += keel::as<keel::u32>(fdoc.figures[i].axes.size());
        for (const auto& ax : fdoc.figures[i].axes) {
            totalSeries += keel::as<keel::u32>(ax.series.size());
            if (ax.is_3d) any3d = true;
        }
        target.figDocs.push_back(ConvertFigToPlotDoc(fdoc.figures[i], keel::as<keel::i32>(i + 1u)));
    }

    target.figMeta.figureCount = keel::as<keel::u32>(target.figDocs.size());
    target.figMeta.axesCount = totalAxes;
    target.figMeta.seriesCount = totalSeries;
    target.figMeta.has3D = any3d;
    target.figMeta.schemaLabel = keel::String::from(
        fdoc.schema == keel::figfile::FigSchema::Hg2 ? "MATLAB HG2 (hgM_070000)" : "MATLAB HG1 (hgS_070000)"
    );

#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    // Also populate MAT TOC so `View As -> Items` lets users drill into raw Handle Graphics structs/arrays!
    auto tocRes = target.hasFullBytesInMemory
        ? keel::matfile::decode_toc(target.inMemoryBytes.as_ref())
        : keel::matfile::read_file_toc(target.diskPath.as_ref());
    if (tocRes) {
        target.matToc = keel::move(tocRes.value());
        target.hasMatToc = true;
    }
#endif

    target.ok = true;
    return true;
#else
    keel::discard(virtualReader);
    target.ok = false;
    target.errorMsg = keel::String::from("MATLAB .fig support not compiled in");
    return false;
#endif
}

InspectNodeSnapshot ComputeFigNode(
    LoadedTarget& target,
    keel::ArrayRef<InspectStep> subPath
) {
#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
    if (!subPath.empty()) {
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
        if (target.hasMatToc) {
            return ComputeMatNode(target, subPath);
        }
#endif
        InspectNodeSnapshot err{};
        err.errorMsg = keel::String::from("Raw MAT tree unavailable for .fig subpath");
        return err;
    }

    InspectNodeSnapshot snap{};
#if defined(GUIKIT_INSPECTOR_HAS_MATFILE)
    if (target.hasMatToc) {
        snap = ComputeMatNode(target, {});
    }
#endif
    snap.ok = true;
    snap.kind = InspectNodeKind::Figure;
    snap.title = (!target.figDocs.empty() && !target.figDocs[0].name.empty())
        ? target.figDocs[0].name.clone()
        : target.displayName.clone();
    snap.formatBadge = keel::String::from("FIG");
    snap.figure = target.figMeta.Clone();
    snap.binary.totalBytes = target.totalByteSize;
    snap.binary.mimeType = keel::String::from(target.typeInfo.mime_type);
    snap.viewMask = InspectViewMask::Figure | InspectViewMask::Hex;
    if (!snap.children.empty() || !snap.attributes.empty()) {
        snap.viewMask |= InspectViewMask::Container;
    }
    PushAttr(snap.attributes, "FigureSchema", target.figMeta.schemaLabel.as_ref());
    PushAttr(snap.attributes, "Figures", keel::format("{}", target.figMeta.figureCount).as_ref());
    PushAttr(snap.attributes, "Subplots", keel::format("{}", target.figMeta.axesCount).as_ref());
    PushAttr(snap.attributes, "Series", keel::format("{}", target.figMeta.seriesCount).as_ref());

    snap.subtitle = keel::format(
        "{} subplot{}, {} series ({})",
        target.figMeta.axesCount,
        target.figMeta.axesCount == 1u ? "" : "s",
        target.figMeta.seriesCount,
        target.figMeta.schemaLabel.as_ref()
    );
    return snap;
#else
    keel::discard(target);
    keel::discard(subPath);
    InspectNodeSnapshot err{};
    err.errorMsg = keel::String::from("MATLAB .fig support unavailable");
    return err;
#endif
}

bool QueryTargetFigures(
    const LoadedTarget& target,
    keel::Array<guikit::plot::FigureDocument>& outFigures
) {
    outFigures.clear();
#if defined(GUIKIT_INSPECTOR_HAS_FIGFILE)
    if (target.figDocs.empty()) {
        return false;
    }
    outFigures.reserve(target.figDocs.size());
    for (keel::usize i = 0u; i < target.figDocs.size(); ++i) {
        outFigures.push_back(CloneFigureDocument(target.figDocs[i]));
    }
    return true;
#else
    keel::discard(target);
    return false;
#endif
}

} // namespace guikit::inspector::detail
