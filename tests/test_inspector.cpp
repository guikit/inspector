#include "guikit/core.hpp"
#include "guikit/inspector.hpp"
#include "keel/keel.h"
#include "keel/math.h"

#if defined(TEST_INSPECTOR_HAS_SW)
#include "guikit/sw.hpp"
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
    InspectorView& view,
    keel::u32 frames = 2u
) {
    NullCanvas nullCanvas{};
#if defined(TEST_INSPECTOR_HAS_SW)
    auto swCanvas = guikit::sw::CreateSwCanvas(false);
    ICanvas& canvas = swCanvas ? *swCanvas : static_cast<ICanvas&>(nullCanvas);
#else
    ICanvas& canvas = nullCanvas;
#endif
    ui.BindCanvas(&canvas);
    for (keel::u32 i = 0u; i < frames; ++i) {
        ui.BeginFrame(Vec2{960.0f, 640.0f}, 1.0f);
        view.Render(ui, src);
        ui.EndFrame(canvas);
    }
    ui.ClearCanvas();
}

} // namespace

void TestInspectorInMemoryAllViewsAndModal() {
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
    KEEL_CHECK(snap.tensor.Numel() == 24u);

    InspectSliceSpec sl{};
    sl.rowDim = 0u;
    sl.colDim = 1u;
    sl.fixedIndices.push_back(0u);
    sl.fixedIndices.push_back(0u);
    sl.fixedIndices.push_back(1u); // 2nd page -> linear offset 12
    InspectTensorTile tile{};
    KEEL_REQUIRE(mem.QueryTensorTile("mem://cube", {}, sl, 0u, 0u, 4u, 3u, tile, pending));
    KEEL_CHECK(tile.rowCount == 4u);
    KEEL_CHECK(tile.colCount == 3u);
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

    // 3. 3D DICOM Volume (3 slices of 32x32 HU)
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
    keel::Array<keel::f32> huVol{};
    huVol.resize(3u * 32u * 32u);
    for (keel::usize i = 0u; i < huVol.size(); ++i) {
        huVol[i] = -1000.0f + keel::as<keel::f32>(i % 1500u);
    }
    InspectAttribute tags[2]{};
    tags[0].tagText = keel::String::from("(0010,0010)");
    tags[0].key = keel::String::from("PatientName");
    tags[0].vrText = keel::String::from("PN");
    tags[0].valueText = keel::String::from("PHANTOM^TEST");
    tags[1].tagText = keel::String::from("(0008,0060)");
    tags[1].key = keel::String::from("Modality");
    tags[1].vrText = keel::String::from("CS");
    tags[1].valueText = keel::String::from("CT");
    mem.PutDicomVolumeF32(
        "mem://ct",
        {},
        dcmMeta,
        huVol.as_ref(),
        keel::ArrayRef<InspectAttribute>(tags, 2u)
    );

    // Headless render across Tensor, Signal, DICOM, and InspectorModal
    Context ui{};
    InspectorView view{};
    view.OpenTarget("mem://cube");
    PumpHeadlessFrames(ui, mem, view, 2u);

    view.OpenTarget("mem://chirp");
    PumpHeadlessFrames(ui, mem, view, 2u);

    view.OpenTarget("mem://ct");
    PumpHeadlessFrames(ui, mem, view, 2u);
    view.SetViewMode(InspectViewMode::Tensor);
    PumpHeadlessFrames(ui, mem, view, 1u);

    InspectorModal modal{};
    modal.Open("mem://ct");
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

void TestInspectorFileFormatsSyncAndAsync() {
    auto tmpDirRes = keel::fs_temp_dir();
    KEEL_REQUIRE(tmpDirRes);
    const keel::String baseDir = keel::format("{}/guikit_inspector_test", tmpDirRes.value().as_ref());
    keel::discard(keel::fs_create_dirs(baseDir.as_ref()));

    FileInspectSource fileSrc(false); // Synchronous deterministic verification first

    // 1. CSV file
    const keel::String csvPath = keel::format("{}/sensors.csv", baseDir.as_ref());
    const keel::StringRef csvBody = "Time,Voltage,Label\n0.0,1.25,Idle\n0.1,3.30,Active\n0.2,3.28,Active\n";
    KEEL_REQUIRE(keel::fs_write_file(
        csvPath.as_ref(),
        keel::ByteRef(reinterpret_cast<const keel::u8*>(csvBody.data()), csvBody.size())
    ).is_ok());
    KEEL_CHECK(FileInspectSource::CanInspectFile(csvPath.as_ref()));
    {
        InspectNodeSnapshot snap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(csvPath.as_ref(), {}, snap, pending));
        KEEL_CHECK(snap.kind == InspectNodeKind::Table);
        KEEL_CHECK(snap.tensor.dims[0] == 3u);
        KEEL_CHECK(snap.tensor.tableColumns.size() == 3u);
        KEEL_CHECK(snap.tensor.tableColumns[1].name == "Voltage");
    }

#if defined(TEST_INSPECTOR_HAS_MATFILE)
    // 2. MAT v7 file with matrix + struct
    const keel::String matPath = keel::format("{}/experiment.mat", baseDir.as_ref());
    {
        const keel::usize mDims[2] = {3u, 2u};
        const keel::f64 mVals[6] = {10.0, 20.0, 30.0, 40.0, 50.0, 60.0};
        keel::matfile::MatVar v1(
            keel::String::from("weights"),
            keel::matfile::MatArray::from_f64(
                keel::ArrayRef<keel::usize>(mDims, 2u),
                keel::ArrayRef<keel::f64>(mVals, 6u)
            )
        );
        keel::matfile::MatVar vars[1] = {keel::move(v1)};
        KEEL_REQUIRE(keel::matfile::write_file(matPath.as_ref(), keel::ArrayRef<keel::matfile::MatVar>(vars, 1u)).is_ok());
    }
    {
        InspectNodeSnapshot rootSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(matPath.as_ref(), {}, rootSnap, pending));
        KEEL_CHECK(rootSnap.kind == InspectNodeKind::Container);
        KEEL_REQUIRE(rootSnap.children.size() == 1u);
        KEEL_CHECK(rootSnap.children[0].name == "weights");

        InspectStep step[1] = {rootSnap.children[0].step.Clone()};
        InspectNodeSnapshot varSnap{};
        KEEL_REQUIRE(fileSrc.QueryNode(matPath.as_ref(), keel::ArrayRef<InspectStep>(step, 1u), varSnap, pending));
        KEEL_CHECK(varSnap.kind == InspectNodeKind::Tensor);
        InspectTensorTile tile{};
        InspectSliceSpec sl{};
        KEEL_REQUIRE(fileSrc.QueryTensorTile(
            matPath.as_ref(),
            keel::ArrayRef<InspectStep>(step, 1u),
            sl,
            0u,
            0u,
            3u,
            2u,
            tile,
            pending
        ));
        KEEL_CHECK(keel::abs(tile.realValues[0] - 10.0) < 1.0e-9);
        KEEL_CHECK(keel::abs(tile.realValues[5] - 60.0) < 1.0e-9);
    }
#endif

#if defined(TEST_INSPECTOR_HAS_HDF5)
    // 3. HDF5 file with subgroup + dataset + attribute
    const keel::String h5Path = keel::format("{}/telemetry.h5", baseDir.as_ref());
    {
        auto fRes = keel::hdf5::File::create(h5Path.as_ref());
        KEEL_REQUIRE(fRes);
        auto grpRes = fRes.value().create_group("sensors");
        KEEL_REQUIRE(grpRes);
        const keel::u64 dsDims[2] = {4u, 4u};
        auto spRes = keel::hdf5::Dataspace::simple(keel::ArrayRef<keel::u64>(dsDims, 2u));
        KEEL_REQUIRE(spRes);
        auto dsRes = grpRes.value().create_dataset("temp", keel::hdf5::Datatype::float32(), spRes.value());
        KEEL_REQUIRE(dsRes);
        keel::f32 buf[16]{};
        for (keel::u32 i = 0u; i < 16u; ++i) buf[i] = keel::as<keel::f32>(i) * 2.5f;
        KEEL_REQUIRE(dsRes.value().write_all(
            keel::hdf5::Datatype::float32(),
            keel::ByteRef(reinterpret_cast<const keel::u8*>(buf), sizeof(buf))
        ).is_ok());
        KEEL_REQUIRE(fRes.value().close().is_ok());
    }
    {
        InspectStep steps[2]{};
        steps[0].name = keel::String::from("sensors");
        steps[1].name = keel::String::from("temp");
        InspectNodeSnapshot dsSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(h5Path.as_ref(), keel::ArrayRef<InspectStep>(steps, 2u), dsSnap, pending));
        KEEL_CHECK(dsSnap.kind == InspectNodeKind::Tensor);
        KEEL_CHECK(dsSnap.canViewAsImage);
        InspectTensorTile tile{};
        InspectSliceSpec sl{};
        KEEL_REQUIRE(fileSrc.QueryTensorTile(
            h5Path.as_ref(),
            keel::ArrayRef<InspectStep>(steps, 2u),
            sl,
            1u,
            2u,
            2u,
            2u,
            tile,
            pending
        ));
        // Element (1, 2) in 4x4 row-major is (1*4 + 2) * 2.5 = 15.0
        KEEL_CHECK(keel::abs(tile.realValues[0] - 15.0) < 1.0e-5);
    }
#endif

#if defined(TEST_INSPECTOR_HAS_DICOM)
    // 4. Calibrated CT DICOM file with RescaleSlope=1, RescaleIntercept=-1024
    const keel::String dcmPath = keel::format("{}/ct_slice.dcm", baseDir.as_ref());
    {
        keel::dicom::PixelBuffer pb{};
        pb.rows = 16u;
        pb.cols = 16u;
        pb.samples_per_pixel = 1u;
        pb.frames = 1u;
        pb.bits_allocated = 16u;
        pb.bits_stored = 12u;
        pb.sample_format = keel::dicom::SampleFormat::U16;
        pb.data.resize(16u * 16u * sizeof(keel::u16));
        auto* u16s = reinterpret_cast<keel::u16*>(pb.data.data());
        for (keel::u32 i = 0u; i < 256u; ++i) {
            u16s[i] = keel::as<keel::u16>(1024u + i); // -> HU 0 .. 255
        }
        keel::dicom::WriteOptions wopts{};
        wopts.modality = "CT";
        wopts.patient_name = "DOE^JANE";
        wopts.series_description = "Chest CT";
        wopts.has_rescale = true;
        wopts.rescale_slope = 1.0;
        wopts.rescale_intercept = -1024.0;
        wopts.has_window = true;
        wopts.window_width = 1500.0;
        wopts.window_center = -600.0;
        KEEL_REQUIRE(keel::dicom::write_dicom(dcmPath.as_ref(), pb, wopts).is_ok());
    }
    {
        InspectNodeSnapshot dcmSnap{};
        bool pending = false;
        KEEL_REQUIRE(fileSrc.QueryNode(dcmPath.as_ref(), {}, dcmSnap, pending));
        KEEL_CHECK(dcmSnap.kind == InspectNodeKind::Dicom);
        KEEL_CHECK(dcmSnap.image.unitLabel == "HU");
        KEEL_CHECK(dcmSnap.image.presets.size() >= 4u);

        InspectImagePlane plane{};
        KEEL_REQUIRE(fileSrc.QueryImagePlane(dcmPath.as_ref(), {}, 0u, plane, pending));
        KEEL_CHECK(plane.sampleFormat == ImageSampleFormat::Float32);
        KEEL_CHECK(keel::abs(plane.f32Pixels[0] - 0.0f) < 1.0e-4f);
        KEEL_CHECK(keel::abs(plane.f32Pixels[100] - 100.0f) < 1.0e-4f);
    }
#endif

#if defined(TEST_INSPECTOR_HAS_IMAGEFILE) && defined(TEST_INSPECTOR_HAS_AUDIOFILE)
    // 5. PNG + WAV + Async worker verification
    const keel::String pngPath = keel::format("{}/grad.png", baseDir.as_ref());
    {
        keel::Array<keel::u8> rgb{};
        rgb.resize(8u * 8u * 3u);
        for (keel::usize i = 0u; i < rgb.size(); ++i) rgb[i] = keel::as<keel::u8>(i & 0xFFu);
        keel::imagefile::ImageView iv{};
        iv.width = 8u;
        iv.height = 8u;
        iv.channels = 3u;
        iv.sample_type = keel::imagefile::SampleType::U8;
        iv.pixels = rgb.as_ref();
        KEEL_REQUIRE(keel::imagefile::write_image(pngPath.as_ref(), iv).is_ok());
    }
    const keel::String wavPath = keel::format("{}/tone.wav", baseDir.as_ref());
    {
        keel::Array<keel::f32> pcm{};
        pcm.resize(1024u);
        for (keel::u32 i = 0u; i < 1024u; ++i) {
            pcm[i] = 0.5f * keel::sin(2.0f * keel::kPiF * 1000.0f * keel::as<keel::f32>(i) / 48000.0f);
        }
        const auto av = keel::audiofile::AudioView::from_f32(pcm.as_ref(), 1024u, 1u, 48000.0);
        KEEL_REQUIRE(keel::audiofile::write_audio(wavPath.as_ref(), av).is_ok());
    }

    FileInspectSource asyncSrc(true);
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
    KEEL_CHECK(asyncSnap.signal.totalFrames == 1024u);
    KEEL_CHECK(asyncSnap.signal.overviewCols > 0u);

    // Verify seeked streaming sub-window & sample-grid tile decoding without full-file decode
    {
        InspectSignalWindow subWin{};
        bool subPend = false;
        KEEL_REQUIRE(fileSrc.QuerySignalWindow(wavPath.as_ref(), {}, 256u, 128u, subWin, subPend));
        KEEL_CHECK(subWin.startFrame == 256u);
        KEEL_CHECK(subWin.frameCount == 128u);
        KEEL_CHECK(subWin.channels == 1u);
        const keel::f32 expected256 = 0.5f * keel::sin(2.0f * keel::kPiF * 1000.0f * 256.0f / 48000.0f);
        KEEL_CHECK(keel::abs(subWin.planarSamples[0] - expected256) < 1.0e-3f);

        InspectTensorTile wavTile{};
        InspectSliceSpec wavSlice{};
        KEEL_REQUIRE(fileSrc.QueryTensorTile(wavPath.as_ref(), {}, wavSlice, 256u, 0u, 4u, 1u, wavTile, subPend));
        KEEL_CHECK(wavTile.rowCount == 4u && wavTile.colCount == 1u);
        KEEL_CHECK(keel::abs(wavTile.realValues[0] - keel::as<keel::f64>(expected256)) < 1.0e-3);
    }
#endif
}

int main() {
    TestInspectorInMemoryAllViewsAndModal();
    TestInspectorFileFormatsSyncAndAsync();
    if (g_testFailures == 0) {
        keel::println("[PASS] test_inspector (0 failures)");
        return 0;
    }
    keel::eprintln("[FAIL] test_inspector ({} failures)", g_testFailures);
    return 1;
}
