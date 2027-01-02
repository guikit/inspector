#include "guikit/core.hpp"
#include "guikit/inspector.hpp"
#include "keel/keel.h"
#include "keel/math.h"

#if defined(TEST_INSPECTOR_HAS_SW)
#include "guikit/sw.hpp"
#endif

#if defined(TEST_INSPECTOR_HAS_ARCHIVE)
#include "keel/archive.h"
#endif

#if defined(TEST_INSPECTOR_HAS_FIGFILE)
#include "keel/figfile.h"
#endif

#if defined(TEST_INSPECTOR_HAS_MATFILE)
#include "keel/matfile.h"
#endif

#if defined(TEST_INSPECTOR_HAS_HDF5)
#include "keel/hdf5/file.h"
#endif

#if defined(TEST_INSPECTOR_HAS_DICOM)
#include "keel/dicom.h"
#endif

#if defined(TEST_INSPECTOR_HAS_IMAGEFILE)
#include "keel/imagefile.h"
#endif

#if defined(TEST_INSPECTOR_HAS_AUDIOFILE)
#include "keel/audiofile.h"
#endif

namespace {

using namespace guikit;
using namespace guikit::inspector;

static keel::i32 g_testFailures = 0;

#define KEEL_CHECK(cond)                                                             \
    do {                                                                             \
        if (!(cond)) {                                                               \
            keel::eprintln("[FAIL] {} ({}:{})", #cond, __FILE__, __LINE__);          \
            ++g_testFailures;                                                        \
        }                                                                            \
    } while (0)

#define KEEL_REQUIRE(cond)                                                           \
    do {                                                                             \
        if (!(cond)) {                                                               \
            keel::eprintln("[FATAL] {} ({}:{})", #cond, __FILE__, __LINE__);         \
            ++g_testFailures;                                                        \
            return;                                                                  \
        }                                                                            \
    } while (0)

void PumpHeadlessFrames(
    Context& ui,
    IInspectSource& src,
    DataInspector& inspector,
    keel::u32 frames = 2u,
    InspectorEditMode editMode = InspectorEditMode::ReadOnlyToggleable
) {
    NullCanvas nullCanvas{};
#if defined(TEST_INSPECTOR_HAS_SW)
    auto swCanvas = guikit::sw::CreateSwCanvas(false);
    ICanvas& canvas = swCanvas ? *swCanvas : static_cast<ICanvas&>(nullCanvas);
#else
    ICanvas& canvas = nullCanvas;
#endif
    DataInspectorOptions opts{};
    opts.editMode = editMode;

    ui.BindCanvas(&canvas);
    for (keel::u32 i = 0u; i < frames; ++i) {
        ui.BeginFrame(Vec2{1120.0f, 720.0f}, 1.0f);
        inspector.Render(ui, src, opts);
        ui.EndFrame(canvas);
    }
    ui.ClearCanvas();
}

} // namespace

void TestFileClassificationSafety() {
    // Rich structured / archive / media / figure / markdown files -> IsRichInspectableFile == true
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("plot.fig"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("data.mat"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("bundle.zip"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("backup.tar.gz"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("backup.tar.xz"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("dataset.7z"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("config.json"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("layout.xml"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("README.md"));
    KEEL_CHECK(FileInspectSource::IsRichInspectableFile("table.csv"));

    // Executables & IDE source scripts MUST NOT be hijacked by default double-click IsRichInspectableFile!
    const keel::u8 peMagic[4] = {'M', 'Z', 0x90u, 0x00u};
    KEEL_CHECK(!FileInspectSource::IsRichInspectableFile("app.exe", keel::ByteRef(peMagic, 4u)));
    KEEL_CHECK(!FileInspectSource::IsRichInspectableFile("plugin.dll", keel::ByteRef(peMagic, 4u)));
    KEEL_CHECK(!FileInspectSource::IsRichInspectableFile("solver.m"));
    KEEL_CHECK(!FileInspectSource::IsRichInspectableFile("main.cpp"));
    KEEL_CHECK(!FileInspectSource::IsRichInspectableFile("firmware.bin"));

    const auto peInfo = FileInspectSource::ClassifyFile("app.exe", keel::ByteRef(peMagic, 4u));
    KEEL_CHECK(peInfo.is_executable());
    KEEL_CHECK(peInfo.format == keel::FileFormat::Pe);
}

void TestInspectorInMemoryAllNineViewsAndSharedTextSession() {
    InMemoryInspectSource mem{};

    // 1. 3D Tensor (4 x 3 x 2) writable
    const keel::u64 dims[3] = {4u, 3u, 2u};
    keel::Array<keel::f64> vals{};
    vals.resize(24u);
    for (keel::usize i = 0u; i < 24u; ++i) {
        vals[i] = keel::as<keel::f64>(i + 1u) * 1.5;
    }
    mem.PutTensorF64("mem://cube", {}, "cube", keel::ArrayRef<keel::u64>(dims, 3u), vals.as_ref(), true);

    InspectNodeSnapshot snap{};
    bool pending = false;
    KEEL_REQUIRE(mem.QueryNode("mem://cube", {}, snap, pending));
    KEEL_CHECK(!pending);
    KEEL_CHECK(snap.ok);
    KEEL_CHECK(snap.kind == InspectNodeKind::Tensor);
    KEEL_CHECK(snap.CanViewAs(InspectViewMask::Tensor));
    KEEL_CHECK(snap.CanViewAs(InspectViewMask::Hex));

    InspectSliceSpec sl{};
    sl.rowDim = 0u;
    sl.colDim = 1u;
    sl.fixedIndices.push_back(0u);
    sl.fixedIndices.push_back(0u);
    sl.fixedIndices.push_back(1u);
    InspectTensorTile tile{};
    KEEL_REQUIRE(mem.QueryTensorTile("mem://cube", {}, sl, 0u, 0u, 4u, 3u, tile, pending));
    KEEL_CHECK(keel::abs(tile.realValues[0] - 19.5) < 1.0e-9);

    keel::String editErr{};
    KEEL_REQUIRE(mem.CommitTensorCell("mem://cube", {}, sl, 0u, 0u, "42.25", editErr));
    KEEL_REQUIRE(mem.QueryTensorTile("mem://cube", {}, sl, 0u, 0u, 1u, 1u, tile, pending));
    KEEL_CHECK(keel::abs(tile.realValues[0] - 42.25) < 1.0e-9);

    // 2. Stereo Signal
    keel::Array<keel::f32> audio{};
    audio.resize(2u * 2048u);
    for (keel::u32 f = 0u; f < 2048u; ++f) {
        audio[f] = keel::sin(2.0f * keel::kPiF * 440.0f * keel::as<keel::f32>(f) / 48000.0f);
        audio[2048u + f] = 0.5f * keel::cos(2.0f * keel::kPiF * 880.0f * keel::as<keel::f32>(f) / 48000.0f);
    }
    mem.PutSignalF32("mem://chirp", {}, "Stereo Chirp", 48000.0, 2u, 2048u, audio.as_ref());

    // 3. 3D DICOM Volume
    InspectImageMeta dcmMeta{};
    dcmMeta.width = 32u;
    dcmMeta.height = 32u;
    dcmMeta.channels = 1u;
    dcmMeta.pageCount = 3u;
    dcmMeta.modality = keel::String::from("CT");
    dcmMeta.patientName = keel::String::from("PHANTOM^TEST");
    dcmMeta.seriesDescription = keel::String::from("Axial CT Phantom");
    dcmMeta.unitLabel = keel::String::from("HU");
    dcmMeta.hasDefaultWindow = true;
    dcmMeta.defaultWindowWidth = 400.0f;
    dcmMeta.defaultWindowCenter = 40.0f;
    keel::Array<keel::f32> huVol(3u * 32u * 32u, -500.0f);
    InspectAttribute tags[1]{};
    tags[0].tagText = keel::String::from("(0010,0010)");
    tags[0].key = keel::String::from("PatientName");
    tags[0].vrText = keel::String::from("PN");
    tags[0].valueText = keel::String::from("PHANTOM^TEST");
    mem.PutDicomVolumeF32("mem://ct", {}, dcmMeta, huVol.as_ref(), keel::ArrayRef<InspectAttribute>(tags, 1u));

    // 4. Scientific Figure
    {
        guikit::plot::FigureDocument fig{};
        fig.name = keel::String::from("Test Bode");
        auto& ax = fig.AddAxes("Gain");
        const keel::f64 xs[3] = {1.0, 2.0, 3.0};
        const keel::f64 ys[3] = {0.0, -3.0, -6.0};
        ax.AddLine("H", keel::ArrayRef<keel::f64>(xs, 3u), keel::ArrayRef<keel::f64>(ys, 3u));
        mem.PutFigure("mem://fig", {}, "Test Bode", fig);
    }

    // 5. Markdown + Text + Binary Hex
    mem.PutMarkdown(
        "mem://notes.md",
        {},
        "notes.md",
        "# Heading\n\n- [ ] First task\n- [x] Second task\n",
        true
    );
    mem.PutText("mem://code.cpp", {}, "code.cpp", "int x = 42;\n", true, "cpp");
    const keel::u8 binRaw[32] = {
        0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au,
        0x00u, 0x01u, 0x02u, 0x03u, 0x41u, 0x42u, 0x43u, 0x44u
    };
    mem.PutBytes("mem://raw.bin", {}, "raw.bin", keel::ByteRef(binRaw, 16u));

    // Render all 9 views headlessly + verify shared InspectTextSession & dirty-guard!
    Context ui{};
    DataInspector inspector{};

    inspector.OpenTarget("mem://cube");
    PumpHeadlessFrames(ui, mem, inspector, 2u);

    inspector.OpenTarget("mem://chirp");
    PumpHeadlessFrames(ui, mem, inspector, 2u);

    inspector.OpenTarget("mem://ct");
    PumpHeadlessFrames(ui, mem, inspector, 2u);

    inspector.OpenTarget("mem://fig");
    PumpHeadlessFrames(ui, mem, inspector, 2u);

    inspector.OpenTarget("mem://raw.bin");
    inspector.Hex().JumpToOffset(4u, 16u);
    KEEL_CHECK(inspector.Hex().SelectedOffset() == 4u);
    PumpHeadlessFrames(ui, mem, inspector, 2u);

    // Markdown <-> Split <-> Text session sharing + task toggle + dirty prompt + save!
    inspector.OpenTarget("mem://notes.md");
    inspector.Markdown().SetSubMode(MarkdownSubMode::Split);
    PumpHeadlessFrames(ui, mem, inspector, 2u, InspectorEditMode::Editable);
    KEEL_CHECK(inspector.TextSession().IsLoaded());
    KEEL_CHECK(inspector.TextSession().IsEditingEnabled());
    KEEL_CHECK(!inspector.IsDirty());

    // Toggle `- [ ] First task` -> `- [x] First task`
    KEEL_CHECK(inspector.TextSession().ToggleMarkdownTask(0, true));
    KEEL_CHECK(inspector.IsDirty());

    // Switch View As -> Text: session stays dirty and preserves exact edited content!
    inspector.SetViewMode(InspectViewMode::Text);
    PumpHeadlessFrames(ui, mem, inspector, 1u, InspectorEditMode::Editable);
    KEEL_CHECK(inspector.IsDirty());
    KEEL_CHECK(inspector.TextSession().FlatUtf8().find("- [x] First task") != keel::StringRef::npos);

    // RequestTarget while dirty must trigger dirty prompt instead of losing changes!
    inspector.RequestTarget("mem://code.cpp");
    KEEL_CHECK(inspector.HasPendingDirtyPrompt());
    KEEL_CHECK(inspector.RootUri() == "mem://notes.md");
    PumpHeadlessFrames(ui, mem, inspector, 1u, InspectorEditMode::Editable);

    // Save dirty changes and cancel prompt -> verify persisted into InMemoryInspectSource
    KEEL_CHECK(inspector.SaveDirtyChanges(mem));
    KEEL_CHECK(!inspector.IsDirty());
    inspector.CancelDirtyPrompt();
    KEEL_CHECK(mem.GetStoredText("mem://notes.md").as_ref().find("- [x] First task") != keel::StringRef::npos);

    InspectorModal modal{};
    modal.Open("mem://fig");
    KEEL_CHECK(modal.IsOpen());
    NullCanvas nc{};
    ui.BindCanvas(&nc);
    ui.BeginFrame(Vec2{1024.0f, 720.0f}, 1.0f);
    modal.Render(ui, mem);
    ui.EndFrame(nc);
    ui.ClearCanvas();
    modal.Close();
    KEEL_CHECK(!modal.IsOpen());
}

void TestFileFormatsFigJsonXmlTextAndRecursiveArchives() {
    auto tmpDirRes = keel::fs_temp_dir();
    KEEL_REQUIRE(tmpDirRes);
    const keel::String baseDir = keel::format("{}/guikit_inspector_test_v2", tmpDirRes.value().as_ref());
    keel::discard(keel::fs_create_dirs(baseDir.as_ref()));

    FileInspectSource fileSrc(false);

    // 1. JSON file (Object + homogeneous array of objects viewable as Table + editable Text!)
    const keel::String jsonPath = keel::format("{}/metrics.json", baseDir.as_ref());
    const keel::StringRef jsonBody =
        "{\n"
        "  \"run\": \"EXP-9\",\n"
        "  \"sensors\": [\n"
        "    {\"id\": \"S1\", \"val\": 12.5},\n"
        "    {\"id\": \"S2\", \"val\": 19.0}\n"
        "  ]\n"
        "}\n";
    KEEL_REQUIRE(keel::fs_write_text(jsonPath.as_ref(), jsonBody).is_ok());
    {
        InspectNodeSnapshot rootSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(jsonPath.as_ref(), {}, rootSnap, pending));
        KEEL_CHECK(rootSnap.kind == InspectNodeKind::Container);
        KEEL_CHECK(rootSnap.CanViewAs(InspectViewMask::Container));
        KEEL_CHECK(rootSnap.CanViewAs(InspectViewMask::Text));
        KEEL_CHECK(rootSnap.CanViewAs(InspectViewMask::Hex));

        InspectStep step[1]{};
        step[0].kind = InspectStepKind::Child;
        step[0].name = keel::String::from("sensors");
        InspectNodeSnapshot arrSnap{};
        KEEL_REQUIRE(fileSrc.QueryNode(jsonPath.as_ref(), keel::ArrayRef<InspectStep>(step, 1u), arrSnap, pending));
        KEEL_CHECK(arrSnap.CanViewAs(InspectViewMask::Tensor));
        KEEL_CHECK(arrSnap.tensor.isTable);
        KEEL_CHECK(arrSnap.tensor.tableColumns.size() == 2u);

        InspectTensorTile jTile{};
        InspectSliceSpec jSlice{};
        KEEL_REQUIRE(fileSrc.QueryTensorTile(
            jsonPath.as_ref(), keel::ArrayRef<InspectStep>(step, 1u), jSlice, 0u, 0u, 2u, 2u, jTile, pending
        ));
        KEEL_CHECK(jTile.hasStrings);
        KEEL_CHECK(jTile.stringValues[0] == "S1");
    }

#if defined(TEST_INSPECTOR_HAS_XML)
    // 2. XML file
    const keel::String xmlPath = keel::format("{}/device.xml", baseDir.as_ref());
    const keel::StringRef xmlBody =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<device id=\"DEV-42\" rev=\"3\">\n"
        "  <channel name=\"ChA\">48000</channel>\n"
        "  <channel name=\"ChB\">96000</channel>\n"
        "</device>\n";
    KEEL_REQUIRE(keel::fs_write_text(xmlPath.as_ref(), xmlBody).is_ok());
    {
        InspectNodeSnapshot xSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(xmlPath.as_ref(), {}, xSnap, pending));
        KEEL_CHECK(xSnap.ok);
        KEEL_CHECK(xSnap.kind == InspectNodeKind::Container);
        KEEL_CHECK(xSnap.children.size() == 2u);
        KEEL_CHECK(xSnap.CanViewAs(InspectViewMask::Text));
    }
#endif

    // 3. UTF-16LE / CRLF Text file round-trip edit & atomic CommitTextData preserving encoding & EOL!
    const keel::String txtPath = keel::format("{}/notes_utf16.txt", baseDir.as_ref());
    {
        auto encBytes = keel::encode_utf8_to_bytes("Line1\nLine2\n", keel::TextEncoding::Utf16Le, keel::EolKind::CrLf);
        KEEL_REQUIRE(encBytes.is_ok());
        KEEL_REQUIRE(keel::fs_write_file(txtPath.as_ref(), encBytes.value().as_ref()).is_ok());

        InspectTextPayload payload{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryTextData(txtPath.as_ref(), {}, 0u, 65536u, payload, pending));
        KEEL_CHECK(payload.encoding == keel::TextEncoding::Utf16Le);
        KEEL_CHECK(payload.eol == keel::EolKind::CrLf);
        KEEL_CHECK(payload.writable);
        KEEL_CHECK(payload.utf8Text == "Line1\nLine2\n");

        keel::String commitErr{};
        KEEL_REQUIRE(fileSrc.CommitTextData(
            txtPath.as_ref(), {}, "Line1\nUpdated2\nLine3\n", payload.encoding, payload.eol, commitErr
        ));

        auto savedRaw = keel::fs_read_file(txtPath.as_ref());
        KEEL_REQUIRE(savedRaw.is_ok());
        keel::TextEncodingInfo savedInfo{};
        auto decodedBack = keel::decode_text_to_utf8_auto(savedRaw.value().as_ref(), &savedInfo, true);
        KEEL_REQUIRE(decodedBack.is_ok());
        KEEL_CHECK(savedInfo.encoding == keel::TextEncoding::Utf16Le);
        KEEL_CHECK(savedInfo.eol == keel::EolKind::CrLf);
        KEEL_CHECK(decodedBack.value() == "Line1\nUpdated2\nLine3\n");
    }

#if defined(TEST_INSPECTOR_HAS_FIGFILE)
    // 4. MATLAB .fig file -> FigureInspector + raw MAT drill-in + Hex
    const keel::String figPath = keel::format("{}/response.fig", baseDir.as_ref());
    keel::Array<keel::u8> figBytesForArchive{};
    {
        keel::figfile::FigDocument fdoc{};
        keel::figfile::FigFigure ff{};
        ff.name = keel::String::from("Step Response");
        ff.number = 2;
        keel::figfile::FigAxes fax{};
        fax.title = keel::String::from("Output y(t)");
        fax.xlabel = keel::String::from("t (s)");
        fax.ylabel = keel::String::from("Amplitude");
        fax.x_grid = true;
        fax.y_grid = true;
        keel::figfile::FigSeries fs{};
        fs.kind = keel::figfile::FigSeriesKind::Line;
        fs.label = keel::String::from("y(t)");
        for (keel::usize i = 0u; i < 8u; ++i) {
            fs.x.push_back(keel::as<keel::f64>(i) * 0.1);
            fs.y.push_back(1.0 - keel::exp(-keel::as<keel::f64>(i) * 0.4));
        }
        fax.series.push_back(keel::move(fs));
        ff.axes.push_back(keel::move(fax));
        fdoc.figures.push_back(keel::move(ff));

        auto encFig = keel::figfile::encode_fig(fdoc);
        KEEL_REQUIRE(encFig.is_ok());
        figBytesForArchive = encFig.value().clone();
        KEEL_REQUIRE(keel::fs_write_file(figPath.as_ref(), encFig.value().as_ref()).is_ok());
    }
    {
        InspectNodeSnapshot figSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(figPath.as_ref(), {}, figSnap, pending));
        KEEL_CHECK(figSnap.kind == InspectNodeKind::Figure);
        KEEL_CHECK(figSnap.CanViewAs(InspectViewMask::Figure));
        KEEL_CHECK(figSnap.CanViewAs(InspectViewMask::Container));
        KEEL_CHECK(figSnap.CanViewAs(InspectViewMask::Hex));
        KEEL_CHECK(figSnap.figure.axesCount == 1u);
        KEEL_CHECK(figSnap.figure.seriesCount == 1u);

        keel::Array<guikit::plot::FigureDocument> plotFigs{};
        KEEL_REQUIRE(fileSrc.QueryFigureDocument(figPath.as_ref(), {}, plotFigs, pending));
        KEEL_REQUIRE(plotFigs.size() == 1u);
        KEEL_CHECK(plotFigs[0].name == "Step Response");

        Context ui{};
        DataInspector inspector{};
        inspector.OpenTarget(figPath.as_ref());
        PumpHeadlessFrames(ui, fileSrc, inspector, 2u);
    }

    // 4b. MATLAB .fig with custom discrete 5-color LUT + per-axes LUT override + scalar `imagesc` (`ImageIndexed`)
    const keel::String customLutFigPath = keel::format("{}/custom_lut_imagesc.fig", baseDir.as_ref());
    {
        keel::figfile::FigDocument fdoc{};
        keel::figfile::FigFigure ff{};
        ff.name = keel::String::from("Seismic Imagesc");
        // 5-stop custom seismic LUT (blue -> cyan -> white -> orange -> red)
        const keel::f64 custom5[15] = {
            0.0, 0.0, 0.75,
            0.2, 0.6, 1.0,
            1.0, 1.0, 1.0,
            1.0, 0.5, 0.1,
            0.75, 0.0, 0.0
        };
        for (keel::usize ci = 0u; ci < 15u; ++ci) {
            ff.colormap_rgb.push_back(custom5[ci]);
        }
        ff.colormap_name = keel::String::from(keel::figfile::infer_colormap_name(ff.colormap_rgb.as_ref()));

        keel::figfile::FigAxes fax{};
        fax.title = keel::String::from("Field Map");
        fax.colorbar_visible = true;
        keel::figfile::FigSeries img{};
        img.kind = keel::figfile::FigSeriesKind::Image;
        img.grid_rows = 2u;
        img.grid_cols = 3u;
        const keel::f64 cmData[6] = {-2.0, -1.0, 0.0, 0.5, 1.0, 2.0};
        for (keel::usize ci = 0u; ci < 6u; ++ci) {
            img.cdata.push_back(cmData[ci]);
        }
        fax.series.push_back(keel::move(img));
        ff.axes.push_back(keel::move(fax));
        fdoc.figures.push_back(keel::move(ff));
        KEEL_REQUIRE(keel::figfile::write_fig_file(customLutFigPath.as_ref(), fdoc).is_ok());

        keel::Array<guikit::plot::FigureDocument> lutFigs{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryFigureDocument(customLutFigPath.as_ref(), {}, lutFigs, pending));
        KEEL_REQUIRE(lutFigs.size() == 1u && lutFigs[0].axes.size() == 1u);
        const auto& plotAx = lutFigs[0].axes[0];
        KEEL_CHECK(plotAx.colormapName == "custom");
        KEEL_CHECK(plotAx.customColormapLut.size() == 5u);
        KEEL_CHECK(plotAx.customColormapLut[0].b > 180u && plotAx.customColormapLut[0].r == 0u);
        KEEL_CHECK(plotAx.customColormapLut[4].r > 180u && plotAx.customColormapLut[4].b == 0u);
        KEEL_REQUIRE(plotAx.series.size() == 1u);
        KEEL_CHECK(plotAx.series[0].kind == guikit::plot::ChartKind::ImageIndexed);
    }
#endif

#if defined(TEST_INSPECTOR_HAS_ARCHIVE)
    // 5. Recursive Archive Drill-In:
    //    `outer.zip` contains:
    //      - `docs/README.md` (Markdown)
    //      - `plots/response.fig` (MATLAB Figure inside ZIP!)
    //      - `nested/inner.tar.gz` -> containing `data/sensors.csv` (CSV Table inside TAR.GZ inside ZIP!)
    keel::Array<keel::u8> innerTarGzBytes{};
    {
        keel::archive::TarWriter tw{};
        const keel::StringRef csvText = "Channel,RmsV\nCh1,0.707\nCh2,1.414\n";
        KEEL_REQUIRE(tw.add_file(
            "data/sensors.csv",
            keel::ByteRef(reinterpret_cast<const keel::u8*>(csvText.data()), csvText.size())
        ).is_ok());
        innerTarGzBytes = tw.finish_gzip();
        KEEL_REQUIRE(!innerTarGzBytes.empty());
    }

    const keel::String zipPath = keel::format("{}/experiment_bundle.zip", baseDir.as_ref());
    {
        keel::archive::ZipWriter zw{};
        const keel::StringRef mdText = "# Experiment Bundle\n\nArchived report.\n";
        KEEL_REQUIRE(zw.add_file(
            "docs/README.md",
            keel::ByteRef(reinterpret_cast<const keel::u8*>(mdText.data()), mdText.size())
        ).is_ok());
#if defined(TEST_INSPECTOR_HAS_FIGFILE)
        KEEL_REQUIRE(zw.add_file("plots/response.fig", figBytesForArchive.as_ref()).is_ok());
#endif
        KEEL_REQUIRE(zw.add_file("nested/inner.tar.gz", innerTarGzBytes.as_ref()).is_ok());
        const keel::Array<keel::u8> zipBytes = zw.finish();
        KEEL_REQUIRE(!zipBytes.empty());
        KEEL_REQUIRE(keel::fs_write_file(zipPath.as_ref(), zipBytes.as_ref()).is_ok());
    }

    {
        bool pending = false;
        InspectNodeSnapshot zipRoot{};
        KEEL_REQUIRE(fileSrc.QueryNode(zipPath.as_ref(), {}, zipRoot, pending));
        KEEL_CHECK(zipRoot.kind == InspectNodeKind::Container);
        KEEL_CHECK(zipRoot.children.size() >= 2u);

        // Drill into `docs/README.md` inside `outer.zip`
        InspectStep mdSteps[2]{};
        mdSteps[0].name = keel::String::from("docs");
        mdSteps[1].name = keel::String::from("README.md");
        InspectNodeSnapshot mdSnap{};
        KEEL_REQUIRE(fileSrc.QueryNode(zipPath.as_ref(), keel::ArrayRef<InspectStep>(mdSteps, 2u), mdSnap, pending));
        KEEL_CHECK(mdSnap.kind == InspectNodeKind::Markdown);
        KEEL_CHECK(!mdSnap.text.writable); // Archive entries are read-only!

#if defined(TEST_INSPECTOR_HAS_FIGFILE)
        // Drill into `plots/response.fig` inside `outer.zip`!
        InspectStep figSteps[2]{};
        figSteps[0].name = keel::String::from("plots");
        figSteps[1].name = keel::String::from("response.fig");
        InspectNodeSnapshot zFigSnap{};
        KEEL_REQUIRE(fileSrc.QueryNode(zipPath.as_ref(), keel::ArrayRef<InspectStep>(figSteps, 2u), zFigSnap, pending));
        KEEL_CHECK(zFigSnap.kind == InspectNodeKind::Figure);
        keel::Array<guikit::plot::FigureDocument> zFigs{};
        KEEL_REQUIRE(fileSrc.QueryFigureDocument(zipPath.as_ref(), keel::ArrayRef<InspectStep>(figSteps, 2u), zFigs, pending));
        KEEL_CHECK(zFigs.size() == 1u);
#endif

        // Double-nested archive drill-in: `outer.zip` -> `nested/inner.tar.gz` -> `data/sensors.csv`!
        InspectStep deepSteps[4]{};
        deepSteps[0].name = keel::String::from("nested");
        deepSteps[1].name = keel::String::from("inner.tar.gz");
        deepSteps[2].name = keel::String::from("data");
        deepSteps[3].name = keel::String::from("sensors.csv");
        InspectNodeSnapshot csvInTarInZip{};
        KEEL_REQUIRE(fileSrc.QueryNode(
            zipPath.as_ref(),
            keel::ArrayRef<InspectStep>(deepSteps, 4u),
            csvInTarInZip,
            pending
        ));
        KEEL_CHECK(csvInTarInZip.kind == InspectNodeKind::Table);
        KEEL_CHECK(csvInTarInZip.tensor.dims[0] == 2u);
        KEEL_CHECK(csvInTarInZip.tensor.tableColumns.size() == 2u);
        KEEL_CHECK(csvInTarInZip.tensor.tableColumns[1].name == "RmsV");

        // Archive `CanExtractToDisk` & `ExtractToDisk` (single entry, double-nested entry, and full archive root)
        bool extractIsDir = false;
        keel::String extractSuggested{};
        KEEL_CHECK(fileSrc.CanExtractToDisk(zipPath.as_ref(), {}, extractIsDir, extractSuggested));
        KEEL_CHECK(extractIsDir);
        KEEL_CHECK(fileSrc.CanExtractToDisk(
            zipPath.as_ref(), keel::ArrayRef<InspectStep>(mdSteps, 2u), extractIsDir, extractSuggested
        ));
        KEEL_CHECK(!extractIsDir);
        KEEL_CHECK(extractSuggested == "README.md");
        KEEL_CHECK(fileSrc.CanExtractToDisk(
            zipPath.as_ref(), keel::ArrayRef<InspectStep>(deepSteps, 4u), extractIsDir, extractSuggested
        ));
        KEEL_CHECK(!extractIsDir);
        KEEL_CHECK(extractSuggested == "sensors.csv");
        KEEL_CHECK(!fileSrc.CanExtractToDisk(txtPath.as_ref(), {}, extractIsDir, extractSuggested));

        keel::String extractErr{};
        const keel::String extractedMdPath = keel::format("{}/extracted_readme.md", baseDir.as_ref());
        KEEL_REQUIRE(fileSrc.ExtractToDisk(
            zipPath.as_ref(),
            keel::ArrayRef<InspectStep>(mdSteps, 2u),
            extractedMdPath.as_ref(),
            extractErr
        ));
        auto extractedMdRes = keel::fs_read_text(extractedMdPath.as_ref());
        KEEL_REQUIRE(extractedMdRes.is_ok());
        KEEL_CHECK(extractedMdRes.value() == "# Experiment Bundle\n\nArchived report.\n");

        const keel::String extractedDeepCsvPath = keel::format("{}/extracted_sensors.csv", baseDir.as_ref());
        KEEL_REQUIRE(fileSrc.ExtractToDisk(
            zipPath.as_ref(),
            keel::ArrayRef<InspectStep>(deepSteps, 4u),
            extractedDeepCsvPath.as_ref(),
            extractErr
        ));
        auto extractedCsvRes = keel::fs_read_text(extractedDeepCsvPath.as_ref());
        KEEL_REQUIRE(extractedCsvRes.is_ok());
        KEEL_CHECK(extractedCsvRes.value() == "Channel,RmsV\nCh1,0.707\nCh2,1.414\n");

        const keel::String extractedTreeDir = keel::format("{}/extracted_bundle", baseDir.as_ref());
        KEEL_REQUIRE(keel::fs_create_dirs(extractedTreeDir.as_ref()).is_ok());
        KEEL_REQUIRE(fileSrc.ExtractToDisk(zipPath.as_ref(), {}, extractedTreeDir.as_ref(), extractErr));
        const keel::String extractedTreeMd = keel::format("{}/docs/README.md", extractedTreeDir.as_ref());
        KEEL_CHECK(keel::fs_exists(extractedTreeMd.as_ref()));

        // Async non-blocking `QueryFigureDocument`, `QueryTextData`, `QueryByteWindow`, and negative-cache check
        FileInspectSource asyncArchiveSrc(true);
        InspectTextPayload asyncMdPayload{};
        bool asyncArchPending = false;
        for (keel::u32 spin = 0u; spin < 200u; ++spin) {
            keel::discard(asyncArchiveSrc.Pump());
            if (asyncArchiveSrc.QueryTextData(
                    zipPath.as_ref(),
                    keel::ArrayRef<InspectStep>(mdSteps, 2u),
                    0u,
                    4096u,
                    asyncMdPayload,
                    asyncArchPending
                )) {
                break;
            }
            keel::sleep_ms(5u);
        }
        KEEL_CHECK(asyncMdPayload.utf8Text == "# Experiment Bundle\n\nArchived report.\n");

        InspectByteWindow asyncByteWin{};
        for (keel::u32 spin = 0u; spin < 200u; ++spin) {
            keel::discard(asyncArchiveSrc.Pump());
            if (asyncArchiveSrc.QueryByteWindow(
                    zipPath.as_ref(),
                    keel::ArrayRef<InspectStep>(mdSteps, 2u),
                    0u,
                    16u,
                    asyncByteWin,
                    asyncArchPending
                )) {
                break;
            }
            keel::sleep_ms(5u);
        }
        KEEL_CHECK(asyncByteWin.bytes.size() == 16u);

#if defined(TEST_INSPECTOR_HAS_FIGFILE)
        keel::Array<guikit::plot::FigureDocument> asyncFigs{};
        for (keel::u32 spin = 0u; spin < 200u; ++spin) {
            keel::discard(asyncArchiveSrc.Pump());
            if (asyncArchiveSrc.QueryFigureDocument(
                    zipPath.as_ref(),
                    keel::ArrayRef<InspectStep>(figSteps, 2u),
                    asyncFigs,
                    asyncArchPending
                )) {
                break;
            }
            keel::sleep_ms(5u);
        }
        KEEL_CHECK(asyncFigs.size() == 1u);
#endif

        // Negative cache check: missing path finishes once and stops reporting `pending = true`
        const keel::String missingPath = keel::format("{}/does_not_exist_999.bin", baseDir.as_ref());
        InspectByteWindow negWin{};
        bool negPending = true;
        for (keel::u32 spin = 0u; spin < 200u && negPending; ++spin) {
            keel::discard(asyncArchiveSrc.Pump());
            const bool ok = asyncArchiveSrc.QueryByteWindow(missingPath.as_ref(), {}, 0u, 64u, negWin, negPending);
            KEEL_CHECK(!ok);
            if (!negPending) {
                break;
            }
            keel::sleep_ms(5u);
        }
        KEEL_CHECK(!negPending);
    }
#endif

    // 5b. Codepoint-safe UTF-8 & UTF-16LE window seam alignment (0 U+FFFD replacement characters)
    {
        const keel::String utf8SeamPath = keel::format("{}/seam_utf8.txt", baseDir.as_ref());
        keel::String repeatedCyrillic{};
        for (keel::u32 i = 0u; i < 64u; ++i) {
            repeatedCyrillic.append("ПриветМир🔥");
        }
        KEEL_REQUIRE(keel::fs_write_text(utf8SeamPath.as_ref(), repeatedCyrillic.as_ref()).is_ok());

        for (keel::u64 seamOff = 1u; seamOff <= 7u; ++seamOff) {
            InspectTextPayload winPayload{};
            bool seamPending = false;
            KEEL_REQUIRE(fileSrc.QueryTextData(utf8SeamPath.as_ref(), {}, seamOff, 49u, winPayload, seamPending));
            KEEL_CHECK(!winPayload.utf8Text.empty());
            // Ensure zero UTF-8 replacement characters (`\xEF\xBF\xBD`) at arbitrarily misaligned byte offsets!
            KEEL_CHECK(winPayload.utf8Text.as_ref().find("\xEF\xBF\xBD") == keel::kInvalidIndex);
        }

        const keel::String utf16SeamPath = keel::format("{}/seam_utf16le.txt", baseDir.as_ref());
        auto utf16Bytes = keel::encode_utf8_to_bytes(
            repeatedCyrillic.as_ref(),
            keel::TextEncoding::Utf16Le,
            keel::EolKind::Lf
        );
        KEEL_REQUIRE(utf16Bytes.is_ok());
        KEEL_REQUIRE(keel::fs_write_file(utf16SeamPath.as_ref(), utf16Bytes.value().as_ref()).is_ok());

        for (keel::u64 seamOff = 1u; seamOff <= 9u; ++seamOff) {
            InspectTextPayload win16{};
            bool seamPending = false;
            KEEL_REQUIRE(fileSrc.QueryTextData(utf16SeamPath.as_ref(), {}, seamOff, 62u, win16, seamPending));
            KEEL_CHECK(win16.encoding == keel::TextEncoding::Utf16Le);
            KEEL_CHECK(!win16.utf8Text.empty());
            KEEL_CHECK(win16.utf8Text.as_ref().find("\xEF\xBF\xBD") == keel::kInvalidIndex);
        }
    }

    // 5c. Full-file non-blocking HexInspector search beyond 16 MiB + wrap-around + backward search
    {
        constexpr keel::u64 kTotalSize = 20ull * 1024ull * 1024ull; // 20 MiB (> old 16 MiB cap)
        constexpr keel::u64 kMarkerA = 512ull;
        constexpr keel::u64 kMarkerB = 18ull * 1024ull * 1024ull + 123ull; // 18 MiB + 123 B

        class Sparse20MiBSource final : public IInspectSource {
        public:
            keel::u64 Generation() const noexcept override { return 1u; }

            bool QueryNode(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                InspectNodeSnapshot& out,
                bool& outPending
            ) override {
                outPending = false;
                out = InspectNodeSnapshot{};
                out.ok = true;
                out.kind = InspectNodeKind::Binary;
                out.viewMask = InspectViewMask::Hex;
                out.binary.totalBytes = 20ull * 1024ull * 1024ull;
                return true;
            }

            bool QueryTensorTile(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                const InspectSliceSpec& /*slice*/,
                keel::u64 /*startRow*/,
                keel::u64 /*startCol*/,
                keel::u32 /*rowCount*/,
                keel::u32 /*colCount*/,
                InspectTensorTile& /*outTile*/,
                bool& outPending
            ) override {
                outPending = false;
                return false;
            }

            bool QueryTensorStats(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                const InspectSliceSpec& /*slice*/,
                InspectTensorStats& /*outStats*/,
                bool& outPending
            ) override {
                outPending = false;
                return false;
            }

            bool QuerySignalWindow(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                keel::u64 /*startFrame*/,
                keel::u32 /*frameCount*/,
                InspectSignalWindow& /*outWindow*/,
                bool& outPending
            ) override {
                outPending = false;
                return false;
            }

            bool QueryImagePlane(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                keel::u32 /*pageIndex*/,
                InspectImagePlane& /*outPlane*/,
                bool& outPending
            ) override {
                outPending = false;
                return false;
            }

            bool QueryByteWindow(
                keel::StringRef /*rootUri*/,
                keel::ArrayRef<InspectStep> /*path*/,
                keel::u64 byteOffset,
                keel::u32 byteLength,
                InspectByteWindow& out,
                bool& outPending
            ) override {
                constexpr keel::u64 total = 20ull * 1024ull * 1024ull;
                constexpr keel::u64 markerA = 512ull;
                constexpr keel::u64 markerB = 18ull * 1024ull * 1024ull + 123ull;
                outPending = false;
                out = InspectByteWindow{};
                out.totalBytes = total;
                if (byteOffset >= total) {
                    out.offset = total;
                    return true;
                }
                const keel::u64 avail = total - byteOffset;
                const keel::usize n = keel::as<keel::usize>(avail < byteLength ? avail : byteLength);
                out.offset = byteOffset;
                out.bytes.assign(n, 0x00u);

                const keel::u8 sig[6] = {'K', 'E', 'E', 'L', '4', '2'};
                auto stamp = [&](keel::u64 pos) {
                    for (keel::usize i = 0u; i < 6u; ++i) {
                        const keel::u64 p = pos + i;
                        if (p >= byteOffset && p < byteOffset + n) {
                            out.bytes[keel::as<keel::usize>(p - byteOffset)] = sig[i];
                        }
                    }
                };
                stamp(markerA);
                stamp(markerB);
                return true;
            }
        };

        Sparse20MiBSource bigSrc{};
        InspectBinaryMeta bigMeta{};
        bigMeta.totalBytes = kTotalSize;
        NullCanvas nullCanvas{};
        Context ui{};
        ui.BindCanvas(&nullCanvas);
        HexInspector hex{};
        hex.JumpToOffset(1024u, kTotalSize);

        // Forward search from offset 1024 must scan past 16 MiB and hit `kMarkerB` at 18 MiB + 123!
        KEEL_REQUIRE(hex.FindPattern(
            ui, bigSrc, "mem://sparse20m", {}, kTotalSize, "KEEL42", HexSearchMode::Ascii, true
        ));
        for (keel::u32 frame = 0u; frame < 64u && hex.IsSearching(); ++frame) {
            ui.BeginFrame(Vec2{1280.0f, 720.0f}, 1.0f);
            hex.Render(ui, bigSrc, "mem://sparse20m", {}, bigMeta, false);
            ui.EndFrame(nullCanvas);
        }
        KEEL_CHECK(!hex.IsSearching());
        KEEL_CHECK(hex.SelectedOffset() == kMarkerB);

        // Next forward search from `kMarkerB` must wrap around to `kMarkerA` (512)!
        KEEL_REQUIRE(hex.FindPattern(
            ui, bigSrc, "mem://sparse20m", {}, kTotalSize, "KEEL42", HexSearchMode::Ascii, true
        ));
        for (keel::u32 frame = 0u; frame < 64u && hex.IsSearching(); ++frame) {
            ui.BeginFrame(Vec2{1280.0f, 720.0f}, 1.0f);
            hex.Render(ui, bigSrc, "mem://sparse20m", {}, bigMeta, false);
            ui.EndFrame(nullCanvas);
        }
        KEEL_CHECK(!hex.IsSearching());
        KEEL_CHECK(hex.SelectedOffset() == kMarkerA);

        // Backward search from `kMarkerA` must wrap around backwards to `kMarkerB`!
        KEEL_REQUIRE(hex.FindPattern(
            ui, bigSrc, "mem://sparse20m", {}, kTotalSize, "4B 45 45 4C 34 32", HexSearchMode::Hex, false
        ));
        for (keel::u32 frame = 0u; frame < 64u && hex.IsSearching(); ++frame) {
            ui.BeginFrame(Vec2{1280.0f, 720.0f}, 1.0f);
            hex.Render(ui, bigSrc, "mem://sparse20m", {}, bigMeta, false);
            ui.EndFrame(nullCanvas);
        }
        KEEL_CHECK(!hex.IsSearching());
        KEEL_CHECK(hex.SelectedOffset() == kMarkerB);
        ui.ClearCanvas();
    }

#if defined(TEST_INSPECTOR_HAS_MATFILE) && defined(TEST_INSPECTOR_HAS_HDF5) && defined(TEST_INSPECTOR_HAS_DICOM) && defined(TEST_INSPECTOR_HAS_IMAGEFILE) && defined(TEST_INSPECTOR_HAS_AUDIOFILE)
    // 6. MAT + HDF5 + DICOM + PNG + WAV + Async worker + WakeCallback verification
    const keel::String wavPath = keel::format("{}/tone.wav", baseDir.as_ref());
    {
        keel::Array<keel::f32> pcm(1024u, 0.0f);
        for (keel::u32 i = 0u; i < 1024u; ++i) {
            pcm[i] = 0.5f * keel::sin(2.0f * keel::kPiF * 1000.0f * keel::as<keel::f32>(i) / 48000.0f);
        }
        const auto av = keel::audiofile::AudioView::from_f32(pcm.as_ref(), 1024u, 1u, 48000.0);
        KEEL_REQUIRE(keel::audiofile::write_audio(wavPath.as_ref(), av).is_ok());
    }

    keel::Atomic<keel::u32> wakeCount{0u};
    FileInspectSource asyncSrc(true);
    asyncSrc.SetWakeCallback([&wakeCount]() { wakeCount.fetch_add(1u); });
    InspectNodeSnapshot asyncSnap{};
    bool asyncPending = false;
    keel::discard(asyncSrc.QueryNode(wavPath.as_ref(), {}, asyncSnap, asyncPending));
    for (keel::u32 spin = 0u; spin < 200u && !asyncSnap.ok; ++spin) {
        keel::discard(asyncSrc.Pump());
        if (asyncSrc.QueryNode(wavPath.as_ref(), {}, asyncSnap, asyncPending)) {
            break;
        }
        keel::sleep_ms(5u);
    }
    KEEL_REQUIRE(asyncSnap.ok);
    KEEL_CHECK(asyncSnap.kind == InspectNodeKind::Signal);
    KEEL_CHECK(wakeCount.load() >= 1u);
#endif
}

void TestDataInspectorMenuBarAndDomainExports() {
    auto tmpDirRes = keel::fs_create_temp_dir("guikit_inspector_exports_");
    KEEL_REQUIRE(tmpDirRes.is_ok());
    const keel::String dir = tmpDirRes.value().clone();

    InMemoryInspectSource src{};

    // 1. Tensor + Metadata attributes -> CSV, TSV, Metadata JSON
    {
        keel::StaticArray<keel::u64, 2> dims{2u, 3u};
        keel::StaticArray<keel::f64, 6> vals{1.0, 2.0, 3.0, 4.0, 5.0, 6.0};
        InspectAttribute attrs[2]{};
        attrs[0].key = keel::String::from("Units");
        attrs[0].valueText = keel::String::from("m/s^2");
        attrs[1].key = keel::String::from("Notes");
        attrs[1].valueText = keel::String::from("Line1\n\"Quoted\"");
        src.PutTensorF64(
            "mem://matrix",
            {},
            "AccelMatrix",
            dims.as_ref(),
            vals.as_ref(),
            false,
            keel::ArrayRef<InspectAttribute>(attrs, 2u)
        );

        DataInspector insp{};
        insp.OpenTarget("mem://matrix");

        const keel::String csvOut = keel::format("{}/slice.csv", dir.as_ref());
        const keel::String tsvOut = keel::format("{}/slice.tsv", dir.as_ref());
        const keel::String jsonOut = keel::format("{}/meta.json", dir.as_ref());
        KEEL_CHECK(insp.ExportDelimitedSlice(src, csvOut.as_ref(), ','));
        KEEL_CHECK(insp.ExportDelimitedSlice(src, tsvOut.as_ref(), '\t'));
        KEEL_CHECK(insp.ExportMetadataJson(src, jsonOut.as_ref()));

        auto csvText = keel::fs_read_text(csvOut.as_ref());
        auto tsvText = keel::fs_read_text(tsvOut.as_ref());
        auto jsonText = keel::fs_read_text(jsonOut.as_ref());
        KEEL_REQUIRE(csvText.is_ok() && tsvText.is_ok() && jsonText.is_ok());
        KEEL_CHECK(csvText.value().as_ref().find(",") != keel::kInvalidIndex);
        KEEL_CHECK(tsvText.value().as_ref().find("\t") != keel::kInvalidIndex);
        KEEL_CHECK(jsonText.value().as_ref().find("m/s^2") != keel::kInvalidIndex);
        KEEL_CHECK(jsonText.value().as_ref().find("\\\"Quoted\\\"") != keel::kInvalidIndex);
    }

    // 2. Image -> PNG export
    {
        keel::Array<keel::u8> rgb(16u * 12u * 3u, 0u);
        for (keel::usize i = 0u; i < rgb.size(); ++i) {
            rgb[i] = keel::as<keel::u8>((i * 17u) & 0xFFu);
        }
        src.PutImageU8("mem://img", {}, "TestImg", 16u, 12u, 3u, 1u, rgb.as_ref());

        DataInspector insp{};
        insp.OpenTarget("mem://img");
        const keel::String pngOut = keel::format("{}/img.png", dir.as_ref());
        KEEL_CHECK(insp.ExportImagePng(src, pngOut.as_ref()));
        auto pngBytes = keel::fs_read_file(pngOut.as_ref());
        KEEL_REQUIRE(pngBytes.is_ok() && pngBytes.value().size() > 24u);
        KEEL_CHECK(pngBytes.value()[0] == 0x89u && pngBytes.value()[1] == 'P' &&
                   pngBytes.value()[2] == 'N' && pngBytes.value()[3] == 'G');
    }

    // 3. Figure -> PNG & SVG export
    {
        guikit::plot::FigureDocument fig{};
        fig.name = keel::String::from("WavePlot");
        auto& ax = fig.AddAxes("Sine");
        const keel::f64 xs[3] = {0.0, 0.5, 1.0};
        const keel::f64 ys[3] = {0.0, 1.0, 0.0};
        ax.AddLine("S", keel::ArrayRef<keel::f64>(xs, 3u), keel::ArrayRef<keel::f64>(ys, 3u));
        src.PutFigure("mem://fig", {}, "WavePlot", fig);

        DataInspector insp{};
        insp.OpenTarget("mem://fig");
        const keel::String figPng = keel::format("{}/fig.png", dir.as_ref());
        const keel::String figSvg = keel::format("{}/fig.svg", dir.as_ref());
        KEEL_CHECK(insp.ExportFigurePng(src, figPng.as_ref(), 400u, 300u));
        KEEL_CHECK(insp.ExportFigureSvg(src, figSvg.as_ref(), 400u, 300u));

        auto pngBytes = keel::fs_read_file(figPng.as_ref());
        auto svgText = keel::fs_read_text(figSvg.as_ref());
        KEEL_REQUIRE(pngBytes.is_ok() && pngBytes.value().size() > 24u);
        KEEL_CHECK(pngBytes.value()[0] == 0x89u && pngBytes.value()[1] == 'P');
        KEEL_REQUIRE(svgText.is_ok());
        KEEL_CHECK(svgText.value().as_ref().find("<svg") != keel::kInvalidIndex);
    }

    // 4. Signal -> IEEE Float32 RIFF WAV export
    {
        keel::Array<keel::f32> planar(512u * 2u, 0.25f);
        src.PutSignalF32("mem://sig", {}, "StereoClip", 48000.0, 2u, 512u, planar.as_ref());

        DataInspector insp{};
        insp.OpenTarget("mem://sig");
        const keel::String wavOut = keel::format("{}/clip.wav", dir.as_ref());
        KEEL_CHECK(insp.ExportSignalWav(src, wavOut.as_ref()));
        auto wavBytes = keel::fs_read_file(wavOut.as_ref());
        KEEL_REQUIRE(wavBytes.is_ok());
        KEEL_CHECK(wavBytes.value().size() == 44u + 512u * 2u * sizeof(keel::f32));
        KEEL_CHECK(wavBytes.value()[0] == 'R' && wavBytes.value()[1] == 'I' &&
                   wavBytes.value()[8] == 'W' && wavBytes.value()[9] == 'A');
    }

    // 5. Raw Bytes + Unified Toolbar/MenuBar + inline RenderNavigationControls render pass
    {
        const keel::u8 rawPayload[8] = {0xDEu, 0xADu, 0xBEu, 0xEFu, 0x01u, 0x02u, 0x03u, 0x04u};
        src.PutBytes("mem://raw", {}, "Blob", keel::ByteRef(rawPayload, 8u));

        DataInspector insp{};
        insp.OpenTarget("mem://raw");
        const keel::String binOut = keel::format("{}/blob.bin", dir.as_ref());
        KEEL_CHECK(insp.ExportRawBytes(src, binOut.as_ref()));
        auto binBytes = keel::fs_read_file(binOut.as_ref());
        KEEL_REQUIRE(binBytes.is_ok() && binBytes.value().size() == 8u);
        KEEL_CHECK(binBytes.value()[0] == 0xDEu && binBytes.value()[3] == 0xEFu);

        NullCanvas nc{};
        Context ui{};
        ui.BindCanvas(&nc);
        DataInspectorOptions opts{};
        opts.showNavigationBar = false;
        opts.showExtractButton = false;

        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        {
            auto tb = Toolbar(ui, {.style = ToolbarStyle::Header, .overflow = ToolbarOverflow::Clip, .size = UiSize::Sm});
            {
                auto mb = MenuBar(ui, {.overflow = MenuBarOverflow::Clip, .size = UiSize::Sm});
                if (auto vm = mb.Menu("View")) {
                    insp.RenderViewMenuItems(vm, ui);
                }
                if (auto em = mb.Menu("Export")) {
                    insp.RenderExportMenuItems(em, ui, src, dir.as_ref());
                }
            }
            tb.Separator();
            insp.RenderNavigationControls(ui, src, opts);
        }
        insp.Render(ui, src, opts);
        ui.EndFrame(nc);
        ui.ClearCanvas();
    }

    // 6. Container carrying both child nodes and metadata attributes -> independent Nodes / Meta view modes
    {
        InspectChildItem kids[1]{};
        kids[0].name = keel::String::from("dataset_1");
        kids[0].typeLabel = keel::String::from("Float64");
        kids[0].canDrill = false;
        InspectAttribute attrs[1]{};
        attrs[0].key = keel::String::from("Author");
        attrs[0].valueText = keel::String::from("KeelLab");
        src.PutContainer(
            "mem://h5root",
            {},
            "root.h5",
            "HDF5",
            keel::ArrayRef<InspectChildItem>(kids, 1u),
            keel::ArrayRef<InspectAttribute>(attrs, 1u)
        );

        DataInspector insp{};
        insp.OpenTarget("mem://h5root");
        NullCanvas nc{};
        Context ui{};
        ui.BindCanvas(&nc);

        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        insp.Render(ui, src);
        ui.EndFrame(nc);
        KEEL_CHECK(insp.Container().ActiveTab() == ContainerInspectorTab::Nodes);

        insp.SetViewMode(InspectViewMode::Meta);
        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        insp.Render(ui, src);
        ui.EndFrame(nc);
        KEEL_CHECK(insp.Container().ActiveTab() == ContainerInspectorTab::Meta);

        insp.SetViewMode(InspectViewMode::Nodes);
        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        insp.Render(ui, src);
        ui.EndFrame(nc);
        KEEL_CHECK(insp.Container().ActiveTab() == ContainerInspectorTab::Nodes);
        ui.ClearCanvas();
    }

    // 7. In-memory Table string cell drill-in (with Transpose canonical coordinates) + writable text save-back
    {
        InspectTableColumn cols[2]{};
        cols[0].name = keel::String::from("Id");
        cols[1].name = keel::String::from("ConfigXml");
        keel::String cells[4]{
            keel::String::from("101"),
            keel::String::from("<?xml version=\"1.0\"?><Setup><Gain>12</Gain></Setup>"),
            keel::String::from("102"),
            keel::String::from("{\"probe\":\"PA64\",\"elements\":64}")
        };
        src.PutTable(
            "mem://tbl",
            {},
            "Runs",
            keel::ArrayRef<InspectTableColumn>(cols, 2u),
            2u,
            keel::ArrayRef<keel::String>(cells, 4u),
            {},
            true // writable
        );

        InspectNodeSnapshot tblSnap{};
        bool pending = false;
        KEEL_REQUIRE(src.QueryNode("mem://tbl", {}, tblSnap, pending));

        TensorInspector ten{};
        // Swap axes (Transpose: viewRow = col, viewCol = row) and verify canonical cell coordinates!
        ten.SwapAxes();
        InspectStep cellStep{};
        ten.BuildDrillCellStep(tblSnap.tensor, 1u, 0u, cellStep); // col=1 ("ConfigXml"), row=0
        KEEL_CHECK(cellStep.kind == InspectStepKind::Cell);
        KEEL_REQUIRE(cellStep.coords.size() == 2u);
        KEEL_CHECK(cellStep.coords[0] == 0u && cellStep.coords[1] == 1u);
        KEEL_CHECK(cellStep.name == "[1, ConfigXml]");

        InspectNodeSnapshot cellSnap{};
        KEEL_REQUIRE(src.QueryNode("mem://tbl", keel::ArrayRef<InspectStep>(&cellStep, 1u), cellSnap, pending));
        KEEL_CHECK(cellSnap.ok && cellSnap.kind == InspectNodeKind::Text);
        KEEL_CHECK(cellSnap.text.languageHint == "xml");
        KEEL_CHECK(cellSnap.text.writable);

        InspectTextPayload cellTxt{};
        KEEL_REQUIRE(src.QueryTextData("mem://tbl", keel::ArrayRef<InspectStep>(&cellStep, 1u), 0u, 65536u, cellTxt, pending));
        KEEL_CHECK(cellTxt.utf8Text.as_ref().find("<Gain>12</Gain>") != keel::kInvalidIndex);

        keel::String saveErr{};
        KEEL_CHECK(src.CommitTextData(
            "mem://tbl",
            keel::ArrayRef<InspectStep>(&cellStep, 1u),
            "<?xml version=\"1.0\"?><Setup><Gain>24</Gain></Setup>",
            keel::TextEncoding::Utf8,
            keel::EolKind::Lf,
            saveErr
        ));
        InspectTensorTile checkTile{};
        InspectSliceSpec defSlice{};
        KEEL_REQUIRE(src.QueryTensorTile("mem://tbl", {}, defSlice, 0u, 1u, 1u, 1u, checkTile, pending));
        KEEL_CHECK(checkTile.hasStrings && !checkTile.stringValues.empty());
        KEEL_CHECK(checkTile.stringValues[0].as_ref().find("<Gain>24</Gain>") != keel::kInvalidIndex);
    }

#if defined(TEST_INSPECTOR_HAS_HDF5)
    // 8. HDF5 scalar XML string dataset (`BusinessSetup`) + 2D string dataset cell drill-in
    {
        const keel::String h5Path = keel::format("{}/penelope_mock.nde", dir.as_ref());
        {
            auto fRes = keel::hdf5::File::create(h5Path.as_ref());
            KEEL_REQUIRE(fRes.is_ok());
            auto& h5 = fRes.value();

            const auto scalarSpace = keel::hdf5::Dataspace::scalar();
            auto dsXmlRes = h5.create_dataset(
                "BusinessSetup",
                keel::hdf5::Datatype::fixed_string(128u),
                scalarSpace
            );
            KEEL_REQUIRE(dsXmlRes.is_ok());
            const keel::StringRef xmlBody = "<?xml version=\"1.0\" encoding=\"utf-8\"?><BusinessSetup><Probe id=\"PA64\"/></BusinessSetup>";
            KEEL_REQUIRE(dsXmlRes.value().write_strings(scalarSpace, keel::ArrayRef<keel::StringRef>(&xmlBody, 1u)).is_ok());

            auto attrRes = dsXmlRes.value().create_attribute(
                "SchemaVersion",
                keel::hdf5::Datatype::fixed_string(16u),
                scalarSpace
            );
            KEEL_REQUIRE(attrRes.is_ok());
            const keel::StringRef verStr = "2.1";
            KEEL_REQUIRE(attrRes.value().write_strings(keel::ArrayRef<keel::StringRef>(&verStr, 1u)).is_ok());

            const keel::u64 matDims[2] = {2u, 2u};
            auto matSpaceRes = keel::hdf5::Dataspace::simple(keel::ArrayRef<keel::u64>(matDims, 2u));
            KEEL_REQUIRE(matSpaceRes.is_ok());
            auto dsGridRes = h5.create_dataset(
                "LogCells",
                keel::hdf5::Datatype::vlen_string(),
                matSpaceRes.value()
            );
            KEEL_REQUIRE(dsGridRes.is_ok());
            const keel::StringRef gridStrings[4] = {
                "plain cell 0,0",
                "{\"channel\":1,\"status\":\"OK\"}",
                "plain cell 1,0",
                "<Note><Msg>Calibrated</Msg></Note>"
            };
            KEEL_REQUIRE(dsGridRes.value().write_strings(
                matSpaceRes.value(),
                keel::ArrayRef<keel::StringRef>(gridStrings, 4u)
            ).is_ok());
            KEEL_REQUIRE(h5.close().is_ok());
        }

        FileInspectSource fsrc(false);
        bool pending = false;

        // Root group listing shows scalar string preview and `Text` kind
        InspectNodeSnapshot rootSnap{};
        KEEL_REQUIRE(fsrc.QueryNode(h5Path.as_ref(), {}, rootSnap, pending));
        bool foundBizPreview = false;
        for (keel::usize i = 0u; i < rootSnap.children.size(); ++i) {
            if (rootSnap.children[i].name == "BusinessSetup") {
                KEEL_CHECK(rootSnap.children[i].kind == InspectNodeKind::Text);
                KEEL_CHECK(rootSnap.children[i].preview.as_ref().find("<BusinessSetup>") != keel::kInvalidIndex);
                foundBizPreview = true;
            }
        }
        KEEL_CHECK(foundBizPreview);

        // Scalar XML dataset opens directly as `Text` by default AND exposes XML `Nodes` + HDF5 `Meta` + `Hex`!
        InspectStep bizStep{};
        bizStep.kind = InspectStepKind::Child;
        bizStep.name = keel::String::from("BusinessSetup");
        InspectNodeSnapshot bizSnap{};
        KEEL_REQUIRE(fsrc.QueryNode(h5Path.as_ref(), keel::ArrayRef<InspectStep>(&bizStep, 1u), bizSnap, pending));
        KEEL_CHECK(bizSnap.ok && bizSnap.kind == InspectNodeKind::Text);
        KEEL_CHECK(bizSnap.CanViewAs(InspectViewMask::Text));
        KEEL_CHECK(bizSnap.CanViewAs(InspectViewMask::Container)); // XML DOM `Nodes`!
        KEEL_CHECK(bizSnap.CanViewAs(InspectViewMask::Hex));
        KEEL_CHECK(bizSnap.text.languageHint == "xml");
        KEEL_CHECK(!bizSnap.children.empty()); // `<Probe>` XML child node!
        bool foundH5Attr = false;
        for (keel::usize i = 0u; i < bizSnap.attributes.size(); ++i) {
            if (bizSnap.attributes[i].key == "SchemaVersion" && bizSnap.attributes[i].valueText == "2.1") {
                foundH5Attr = true;
            }
        }
        KEEL_CHECK(foundH5Attr);

        InspectTextPayload bizTxt{};
        KEEL_REQUIRE(fsrc.QueryTextData(h5Path.as_ref(), keel::ArrayRef<InspectStep>(&bizStep, 1u), 0u, 65536u, bizTxt, pending));
        KEEL_CHECK(bizTxt.utf8Text.as_ref().find("PA64") != keel::kInvalidIndex);

        // 2D HDF5 string dataset cell `(0, 1)` containing JSON drills into `Text` + JSON `Nodes`!
        InspectStep drillPath[2]{};
        drillPath[0].kind = InspectStepKind::Child;
        drillPath[0].name = keel::String::from("LogCells");
        drillPath[1].kind = InspectStepKind::Cell;
        drillPath[1].name = keel::String::from("[1, 2]");
        drillPath[1].coords.push_back(0u);
        drillPath[1].coords.push_back(1u);

        InspectNodeSnapshot jsonCellSnap{};
        KEEL_REQUIRE(fsrc.QueryNode(h5Path.as_ref(), keel::ArrayRef<InspectStep>(drillPath, 2u), jsonCellSnap, pending));
        KEEL_CHECK(jsonCellSnap.ok && jsonCellSnap.kind == InspectNodeKind::Text);
        KEEL_CHECK(jsonCellSnap.text.languageHint == "json");
        KEEL_CHECK(jsonCellSnap.CanViewAs(InspectViewMask::Container));
        KEEL_CHECK(jsonCellSnap.children.size() == 2u); // "channel" and "status" JSON keys!
    }
#endif

    // 9. Unified Ctrl+F FindOverlay & Ctrl+G GoToOverlay in HexInspector and TensorInspector
    {
        class TextCaptureCanvas final : public NullCanvas {
        public:
            keel::Array<keel::String> texts{};

            void ClearCaptured() noexcept { texts.clear(); }

            [[nodiscard]] bool HasText(keel::StringRef needle) const noexcept {
                for (keel::usize i = 0u; i < texts.size(); ++i) {
                    if (texts[i].as_ref() == needle) {
                        return true;
                    }
                }
                return false;
            }

            void DrawText(keel::StringRef text, Vec2 pos, keel::f32 fontSize, Color color) override {
                texts.push_back(keel::String::from(text));
                NullCanvas::DrawText(text, pos, fontSize, color);
            }
            void DrawTextStyled(
                keel::StringRef text,
                Vec2 pos,
                keel::f32 fontSize,
                Color color,
                FontStyle style,
                keel::f32 angleDeg = 0.0f
            ) override {
                texts.push_back(keel::String::from(text));
                NullCanvas::DrawTextStyled(text, pos, fontSize, color, style, angleDeg);
            }
            void DrawTextBox(
                keel::StringRef text,
                Rect bounds,
                keel::f32 fontSize,
                Color color,
                keel::f32 alignX = 0.0f,
                keel::f32 alignY = 0.5f
            ) override {
                texts.push_back(keel::String::from(text));
                NullCanvas::DrawTextBox(text, bounds, fontSize, color, alignX, alignY);
            }
            void DrawTextBoxStyled(
                keel::StringRef text,
                Rect bounds,
                keel::f32 fontSize,
                Color color,
                FontStyle style,
                keel::f32 alignX = 0.0f,
                keel::f32 alignY = 0.5f
            ) override {
                texts.push_back(keel::String::from(text));
                NullCanvas::DrawTextBoxStyled(text, bounds, fontSize, color, style, alignX, alignY);
            }
        };

        TextCaptureCanvas nc{};
        Context ui{};
        ui.BindCanvas(&nc);

        auto renderHexFrame = [&](DataInspector& insp) {
            nc.ClearCaptured();
            ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
            insp.Render(ui, src);
            ui.EndFrame(nc);
        };

        // HexInspector: Ctrl+F -> opens FindOverlay ("Txt" mode toggle) -> Ctrl+G switches to GoToOverlay ("Offset:") -> Escape closes
        DataInspector hexInsp{};
        hexInsp.OpenTarget("mem://raw");
        renderHexFrame(hexInsp);
        KEEL_CHECK(!nc.HasText("Txt"));
        KEEL_CHECK(!nc.HasText("Offset:"));

        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(hexInsp);
        KEEL_CHECK(nc.HasText("Txt"));
        KEEL_CHECK(!nc.HasText("Offset:"));

        ui.OnKeyDown(Key::G, {.ctrl = true});
        ui.OnKeyUp(Key::G, {.ctrl = true});
        renderHexFrame(hexInsp);
        KEEL_CHECK(!nc.HasText("Txt"));
        KEEL_CHECK(nc.HasText("Offset:"));

        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderHexFrame(hexInsp);
        KEEL_CHECK(!nc.HasText("Offset:"));

        // TensorInspector: Ctrl+F -> opens FindOverlay ("Aa" toggle) -> typing finds cell immediately -> Escape closes
        DataInspector tenInsp{};
        tenInsp.OpenTarget("mem://tbl");
        renderHexFrame(tenInsp);
        KEEL_CHECK(!nc.HasText("Aa"));

        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(tenInsp);
        KEEL_CHECK(nc.HasText("Aa"));
        // Second settle frame focuses the FindOverlay InputField
        renderHexFrame(tenInsp);

        ui.OnTextInput("PA64");
        renderHexFrame(tenInsp);
        KEEL_CHECK(nc.HasText("[2,2]"));
        KEEL_CHECK(tenInsp.Tensor().Grid().HasSelection());
        KEEL_CHECK(tenInsp.Tensor().Grid().ActiveRow() == 1u && tenInsp.Tensor().Grid().ActiveCol() == 1u);

        // Repeated Ctrl+F while FindOverlay is already focused selects all so typing replaces query cleanly
        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(tenInsp);
        ui.OnTextInput("102");
        renderHexFrame(tenInsp);
        KEEL_CHECK(nc.HasText("[2,1]"));
        KEEL_CHECK(tenInsp.Tensor().Grid().ActiveRow() == 1u && tenInsp.Tensor().Grid().ActiveCol() == 0u);

        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderHexFrame(tenInsp);
        KEEL_CHECK(!nc.HasText("Aa"));

        // TextInspector (Read-Only): no redundant sub-toolbar, Ctrl+F opens inline FindBar immediately
        src.PutText("mem://code", {}, "Sample.json", "{\n  \"alpha\": 1,\n  \"omega\": 2\n}\n", false, "json");
        DataInspector txtInsp{};
        txtInsp.OpenTarget("mem://code");
        renderHexFrame(txtInsp);
        KEEL_CHECK(!txtInsp.Text().LastSearchOpen());
        KEEL_CHECK(!nc.HasText("Go to Line"));
        KEEL_CHECK(!nc.HasText("Minimap"));
        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(txtInsp);
        KEEL_CHECK(txtInsp.Text().LastSearchOpen());
        KEEL_CHECK(nc.HasText("Aa"));
        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderHexFrame(txtInsp);
        KEEL_CHECK(!txtInsp.Text().LastSearchOpen());

        src.PutMarkdown("mem://doc", {}, "Guide.md", "# Heading\n\nSearchable paragraph token.\n", false);
        DataInspector mdInsp{};
        mdInsp.OpenTarget("mem://doc");
        renderHexFrame(mdInsp);
        KEEL_CHECK(!nc.HasText("0/0"));
        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(mdInsp);
        KEEL_CHECK(nc.HasText("0/0"));
        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderHexFrame(mdInsp);
        KEEL_CHECK(!nc.HasText("0/0"));

        // ContainerInspector:
        // 1) Default DataInspector FindBarMode::InlineBar -> hidden until Ctrl+F, Esc closes & resets filter
        InspectChildItem kids[2]{};
        kids[0].name = keel::String::from("AlphaDataset");
        kids[0].typeLabel = keel::String::from("float64");
        kids[0].step.kind = InspectStepKind::Child;
        kids[0].step.name = kids[0].name.clone();
        kids[1].name = keel::String::from("BetaDataset");
        kids[1].typeLabel = keel::String::from("float64");
        kids[1].step.kind = InspectStepKind::Child;
        kids[1].step.name = kids[1].name.clone();
        src.PutContainer("mem://grp", {}, "RootGroup", "HDF5", keel::ArrayRef<InspectChildItem>(kids, 2u));

        DataInspector grpInsp{};
        grpInsp.OpenTarget("mem://grp");
        renderHexFrame(grpInsp);
        KEEL_CHECK(!grpInsp.Container().IsFindOpen());
        KEEL_CHECK(nc.HasText("AlphaDataset") && nc.HasText("BetaDataset"));

        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderHexFrame(grpInsp);
        KEEL_CHECK(grpInsp.Container().IsFindOpen());
        renderHexFrame(grpInsp); // settle focus
        ui.OnTextInput("Beta");
        renderHexFrame(grpInsp);
        KEEL_CHECK(!nc.HasText("AlphaDataset") && nc.HasText("BetaDataset"));
        KEEL_CHECK(nc.HasText("1/2"));

        // Escape in InlineBar mode closes the bar and restores all rows
        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderHexFrame(grpInsp);
        KEEL_CHECK(!grpInsp.Container().IsFindOpen());
        KEEL_CHECK(nc.HasText("AlphaDataset") && nc.HasText("BetaDataset"));

        // 2) PersistentBar mode -> always visible, 1st Esc clears query, 2nd Esc blurs while staying open
        DataInspectorOptions persistOpts{};
        persistOpts.findBarMode = FindBarMode::PersistentBar;
        auto renderPersistFrame = [&](DataInspector& insp) {
            nc.ClearCaptured();
            ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
            insp.Render(ui, src, persistOpts);
            ui.EndFrame(nc);
        };

        DataInspector pGrpInsp{};
        pGrpInsp.OpenTarget("mem://grp");
        renderPersistFrame(pGrpInsp);
        KEEL_CHECK(pGrpInsp.Container().IsFindOpen());
        KEEL_CHECK(nc.HasText("2/2"));

        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        renderPersistFrame(pGrpInsp);
        renderPersistFrame(pGrpInsp);
        ui.OnTextInput("Beta");
        renderPersistFrame(pGrpInsp);
        KEEL_CHECK(!nc.HasText("AlphaDataset") && nc.HasText("BetaDataset"));
        KEEL_CHECK(nc.HasText("1/2"));

        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderPersistFrame(pGrpInsp);
        KEEL_CHECK(pGrpInsp.Container().IsFindOpen());
        KEEL_CHECK(nc.HasText("AlphaDataset") && nc.HasText("BetaDataset"));
        KEEL_CHECK(ui.GetFocusedId().IsValid());

        ui.OnKeyDown(Key::Escape);
        ui.OnKeyUp(Key::Escape);
        renderPersistFrame(pGrpInsp);
        KEEL_CHECK(pGrpInsp.Container().IsFindOpen());
        KEEL_CHECK(!ui.GetFocusedId().IsValid());

        // 3) FindBarPosition::Bottom docks filter bar below table content
        DataInspectorOptions bottomPersistOpts{};
        bottomPersistOpts.findBarMode = FindBarMode::PersistentBar;
        bottomPersistOpts.findBarPosition = FindBarPosition::Bottom;
        DataInspector bGrpInsp{};
        bGrpInsp.OpenTarget("mem://grp");
        nc.ClearCaptured();
        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        bGrpInsp.Render(ui, src, bottomPersistOpts);
        ui.EndFrame(nc);
        KEEL_CHECK(bGrpInsp.Container().IsFindOpen());
        KEEL_CHECK(nc.HasText("2/2"));

        // Async FileInspectSource >128-row CSV search streams tiles without false 0/0 and finds row 260
        const keel::String bigCsvPath = keel::format("{}/big_300_rows.csv", dir.as_ref());
        {
            keel::String csvBody = keel::String::from("Idx,Tag\n");
            for (keel::u32 r = 1u; r <= 300u; ++r) {
                if (r == 260u) {
                    csvBody.append(keel::format("{},NEEDLE_260\n", r).as_ref());
                } else {
                    csvBody.append(keel::format("{},RowVal_{}\n", r, r).as_ref());
                }
            }
            KEEL_REQUIRE(keel::fs_write_file(
                bigCsvPath.as_ref(),
                keel::ByteRef(reinterpret_cast<const keel::u8*>(csvBody.data()), csvBody.size())
            ).is_ok());
        }
        FileInspectSource asyncCsvSrc(true);
        DataInspector asyncTenInsp{};
        asyncTenInsp.OpenTarget(bigCsvPath.as_ref());
        for (keel::u32 spin = 0u; spin < 150u; ++spin) {
            keel::discard(asyncCsvSrc.Pump());
            nc.ClearCaptured();
            ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
            asyncTenInsp.Render(ui, asyncCsvSrc);
            ui.EndFrame(nc);
            if (asyncTenInsp.Snapshot().ok) {
                break;
            }
            keel::sleep_ms(3u);
        }
        KEEL_REQUIRE(asyncTenInsp.Snapshot().ok);

        ui.OnKeyDown(Key::F, {.ctrl = true});
        ui.OnKeyUp(Key::F, {.ctrl = true});
        nc.ClearCaptured();
        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        asyncTenInsp.Render(ui, asyncCsvSrc);
        ui.EndFrame(nc);
        // Settle focus into FindOverlay InputField
        nc.ClearCaptured();
        ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
        asyncTenInsp.Render(ui, asyncCsvSrc);
        ui.EndFrame(nc);

        ui.OnTextInput("NEEDLE_260");
        bool foundRow260 = false;
        for (keel::u32 spin = 0u; spin < 200u; ++spin) {
            keel::discard(asyncCsvSrc.Pump());
            nc.ClearCaptured();
            ui.BeginFrame(Vec2{1024.0f, 640.0f}, 1.0f);
            asyncTenInsp.Render(ui, asyncCsvSrc);
            ui.EndFrame(nc);
            if (nc.HasText("[260,2]")) {
                foundRow260 = true;
                break;
            }
            keel::sleep_ms(3u);
        }
        KEEL_CHECK(foundRow260);
        KEEL_CHECK(asyncTenInsp.Tensor().Grid().ActiveRow() == 259u &&
                   asyncTenInsp.Tensor().Grid().ActiveCol() == 1u);

        ui.ClearCanvas();
    }

    keel::discard(keel::fs_remove_all(dir.as_ref()));
}

int main() {
    TestFileClassificationSafety();
    TestInspectorInMemoryAllNineViewsAndSharedTextSession();
    TestFileFormatsFigJsonXmlTextAndRecursiveArchives();
    TestDataInspectorMenuBarAndDomainExports();
    if (g_testFailures == 0) {
        keel::println("[PASS] test_inspector (0 failures)");
        return 0;
    }
    keel::eprintln("[FAIL] test_inspector ({} failures)", g_testFailures);
    return 1;
}
