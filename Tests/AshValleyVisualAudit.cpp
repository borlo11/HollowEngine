// Manual offline QA executable. Screenshots use production GPU readback; timed benchmark
// frames use RenderFrame/Present with no readback or file I/O inside the measured interval.
#include "AshValleyVisualAccess.h"
#include "RendererTestAccess.h"
#include "TestFiles.h"
#include "Engine/Core/Logger.h"
#include "Game/AshValleyVersion.h"
#include "Game/VegetationPlan.h"
#include "GpuProfilingBenchmark.h"
#include <dwmapi.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <intrin.h>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace hollow;
using namespace hollow::game;
using namespace hollow::test;

namespace {
using Clock = std::chrono::steady_clock;

struct Options {
    std::filesystem::path output = "build/visual-audit";
    int frames = 240;
    int warmup = 40;
    bool capture = true;
    bool benchmark = true;
    GpuBenchmarkOptions profiling;
    // Offline comparison only: the content that existed before the realism pass V3 (procedural
    // General Store facade, procedural trees in the forest pilot grove) with the same cameras.
    bool legacyContent = false;
    bool proceduralStore = false;
    bool proceduralForest = false;
    // Explicit opt-in for the converted external Maple asset. This must never affect the
    // default authored/procedural content selection.
    bool externalMaple = false;
    bool professionalNature = false;
    bool professionalTerrain = false;
    bool professionalWater = false;
    std::vector<std::string> views; // empty: every capture view
    bool dumpVegetation = false;
};

int Integer(std::string_view value, const char* option, int minimum) {
    int result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || result < minimum || result > 100000) {
        throw std::invalid_argument(std::string(option) + " requires an integer in [" + std::to_string(minimum) + ",100000].");
    }
    return result;
}

Options Parse(int argc, char** argv) {
    Options result;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto next = [&]() -> std::string_view {
            if (++i >= argc) throw std::invalid_argument("Missing value for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--output") result.output = std::filesystem::path(next());
        else if (arg == "--frames") result.frames = Integer(next(), "--frames", 1);
        else if (arg == "--warmup") result.warmup = Integer(next(), "--warmup", 0);
        else if (arg == "--mode") result.profiling.mode=next();
        else if (arg == "--quality") result.profiling.quality=next();
        else if (arg == "--view") result.profiling.view=next();
        else if (arg == "--empty") result.profiling.empty=true;
        else if (arg == "--cap-hz") result.profiling.capHz=Integer(next(),"--cap-hz",0);
        else if (arg == "--vsync") {
            const auto value=next();
            if(value!="on"&&value!="off")throw std::invalid_argument("--vsync requires on/off.");
            result.profiling.vsync=value=="on";
        }
        else if (arg == "--legacy-content") result.legacyContent = true;
        else if (arg == "--procedural-store") result.proceduralStore = true;
        else if (arg == "--procedural-forest") result.proceduralForest = true;
        else if (arg == "--external-maple") result.externalMaple = true;
        else if (arg == "--professional-nature") result.professionalNature = true;
        else if (arg == "--professional-terrain") result.professionalTerrain = true;
        else if (arg == "--professional-water") result.professionalWater = true;
        else if (arg == "--dump-vegetation") result.dumpVegetation = true;
        else if (arg == "--views") {
            std::string list(next());
            for (std::size_t start = 0; start <= list.size();) {
                const auto end = std::min(list.find(',', start), list.size());
                if (end > start) result.views.emplace_back(list.substr(start, end - start));
                start = end + 1;
            }
        }
        else if (arg == "--capture-only") result.benchmark = false;
        else if (arg == "--benchmark-only") result.capture = false;
        else throw std::invalid_argument("Unknown option: " + std::string(arg));
    }
    if (!result.capture && !result.benchmark && !result.dumpVegetation) throw std::invalid_argument("Choose capture-only or benchmark-only, not both.");
    result.output = std::filesystem::absolute(result.output);
    if(result.profiling.mode!="presented"&&result.profiling.mode!="offscreen"&&result.profiling.mode!="serialized")throw std::invalid_argument("Unknown profiling mode.");
    if(result.profiling.quality!="all"&&result.profiling.quality!="low"&&result.profiling.quality!="medium"&&result.profiling.quality!="high")throw std::invalid_argument("Unknown quality.");
    const std::array<std::string_view,14> profileViews{"all","main-street","elevated-survey","river-road",
        "general-store-front","general-store-entry","forest-near","forest-mid","forest-elevated-panorama","tree-closeup",
        "fern-closeup","rock-closeup","forest-ground-closeup","terrain-pbr-patch-closeup"};
    if(std::find(profileViews.begin(),profileViews.end(),result.profiling.view)==profileViews.end())throw std::invalid_argument("Unknown profiling view.");
    result.profiling.output=result.output;result.profiling.frames=result.frames;result.profiling.warmup=result.warmup;
    return result;
}

struct View {
    const char* name;
    DirectX::XMFLOAT3 eye;
    float yaw;
    float pitch;
};

constexpr View kMainStreet{"main-street", {-51, 1.55f, -14}, DirectX::XM_PIDIV2, 0};
constexpr View kElevated{"elevated-survey", {-5, 22.65f, -33}, .12f, -.575f};
constexpr View kRiver{"river-road", {31, 1.55f, 16}, -1.1f, -.12f};
constexpr View kPanorama{"valley-panorama", {-57, 28, -34}, .25f, -.25f};
constexpr View kBridge{"old-covered-bridge", {0, 1.55f, 9.5f}, 0, 0};
constexpr View kCommunity{"community-hall", {0, 1.55f, 91.8f}, 0, 0};
constexpr View kResidential{"residential-riverbend", {-36,1.55f,35}, -DirectX::XM_PIDIV2, .10f};
constexpr View kCommercial{"commercial-storefront", {-44,1.55f,-11.4f}, 0, .13f};
constexpr View kVegetation{"riverbank-vegetation", {-12,1.55f,9}, -.50f, -.03f};
constexpr View kTownMap{"town-map", {-5.2f,1.55f,-12.1f}, 0, .03f};
constexpr View kAnnex{"residential-side-wing", {-38,1.55f,40}, -1.968f, .05f};
constexpr View kCorner{"neighborhood-signage", {-34,1.55f,-4}, -2.538f, .12f};
// Realism pass V3. Unobstructed General Store views: the whole street front from the near lane
// (north of the parked pickup), the entrance and left display window, and a three-quarter view
// of the front and east side wall.
constexpr View kStoreFront{"general-store-front", {-44, 1.65f, -13.2f}, 0, .075f};
constexpr View kStoreEntry{"general-store-entry", {-42.6f, 1.6f, -9.0f}, -.30f, .02f};
constexpr View kStoreThreeQuarter{"general-store-three-quarter", {-34.4f, 1.7f, -11.2f}, -.80f, .06f};

// Bridge geometry is intentionally not changed here.  The imported bridge entrances are
// at longitudinal coordinates z=8.668738 and z=23.331262; these are camera-only QA views.
constexpr float kBridgeCenterZ = 16.0f;
const View kBridgeSouth{"bridge-south-entrance", {0, 1.65f, 5.0f}, 0.0f,
    std::atan2(2.0f - 1.65f, 11.0f)};
const View kBridgeNorth{"bridge-north-entrance", {0, 1.65f, 27.0f}, DirectX::XM_PI,
    std::atan2(2.0f - 1.65f, 11.0f)};
constexpr View kBridgeInside{"bridge-inside-passage", {0, 1.65f, 16.0f}, 0.0f, 0.0f};
const View kBridgeSide{"bridge-side-profile", {11.0f, 3.5f, 16.0f}, -DirectX::XM_PIDIV2,
    std::atan2(2.8f - 3.5f, 11.0f)};
const View kBridgeElevated{"bridge-elevated-three-quarter", {12.0f, 10.0f, 6.0f},
    std::atan2(-12.0f, 10.0f), std::atan2(2.8f - 10.0f, std::hypot(12.0f, 10.0f))};

#include "AshValleyForestViews.inl"

void SetView(AshValleyGame& game, const View& view) {
    AshValleyVisualAccess::SetView(game, view.eye, view.yaw, view.pitch);
}

DirectX::XMFLOAT3 Forward(const View& view) {
    return {std::sin(view.yaw) * std::cos(view.pitch), std::sin(view.pitch),
        std::cos(view.yaw) * std::cos(view.pitch)};
}

void LogBridgeDirection(const View& view, std::ostream& log) {
    if (std::string_view(view.name).find("bridge-") != 0) return;
    const auto forward = Forward(view);
    const DirectX::XMFLOAT3 target{0.0f, 2.0f, kBridgeCenterZ};
    const DirectX::XMFLOAT3 delta{target.x - view.eye.x, target.y - view.eye.y,
        target.z - view.eye.z};
    const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    const float dot = (forward.x * delta.x + forward.y * delta.y + forward.z * delta.z) / length;
    log << "Bridge direction " << view.name << ": forward=" << forward.x << ',' << forward.y << ','
        << forward.z << "; center-target dot=" << dot << '\n';
    if (std::string_view(view.name) == "bridge-inside-passage") {
        if (std::abs(forward.x) > 0.001f || std::abs(forward.z - 1.0f) > 0.001f || std::abs(forward.y) > 0.001f)
            throw std::runtime_error("Bridge inside camera is not aligned with longitudinal axis");
        return;
    }
    // Entrance views use the lower passage target (~2 m); side/elevated views use ~2.8 m.
    // The relaxed threshold accounts only for that documented target-height difference.
    if (dot < 0.995f) throw std::runtime_error(std::string("Bridge camera does not point toward center: ") + view.name);
}

void Poll(Application& application) {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        application.InputState().HandleEvent(event);
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            throw std::runtime_error("Visual audit was interrupted by a window close request.");
        }
    }
    application.InputState().Update();
    static_cast<void>(application.Assets().PollHotReload());
}

void CheckDebug(D3D11Renderer& renderer, std::ostream& log, std::string_view stage) {
    bool available = false;
    const auto messages = RendererTestAccess::TakeDebugMessages(renderer, available);
    log << "GPU debug layer " << (available ? "available" : "unavailable") << "; stage " << stage
        << "; warning/error count " << messages.size() << '\n';
    if (!messages.empty()) {
        for (const auto& message : messages) log << message << '\n';
        throw std::runtime_error("D3D11 warning/error during " + std::string(stage) + ": " + messages.front());
    }
}

void LogVideoMemory(D3D11Renderer& renderer, std::ostream& log, std::string_view stage) {
    const auto memory = RendererTestAccess::LocalVideoMemory(renderer);
    log << "Process local video memory (" << stage << "): ";
    if (!memory.available) {
        log << "unavailable (DXGI 1.4 query failed)\n";
        return;
    }
    log << std::fixed << std::setprecision(1) << static_cast<double>(memory.current) / (1024.0 * 1024.0)
        << " MiB in use; budget " << static_cast<double>(memory.budget) / (1024.0 * 1024.0) << " MiB\n"
        << std::defaultfloat;
    std::cout << "Local video memory (" << stage << "): " << memory.current / (1024 * 1024) << " MiB\n";
}

void WritePpm(const CapturedFrame& frame, const std::filesystem::path& path) {
    if (frame.width != 1920 || frame.height != 1080) {
        throw std::runtime_error("The actual GPU capture is not the required 1920x1080 target.");
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << "P6\n" << frame.width << ' ' << frame.height << "\n255\n";
    for (std::size_t offset = 0; offset < frame.rgba.size(); offset += 4) {
        output.write(reinterpret_cast<const char*>(frame.rgba.data() + offset), 3);
    }
    output.close();
    if (!output) throw std::runtime_error("Cannot save GPU capture: " + path.string());
}

void CaptureViews(AshValleyGame& game, Application& application, const RuntimeConfig& config,
        const Options& options, std::ostream& log) {
    std::ofstream manifest(options.output / "captures.csv");
    if (!manifest) throw std::runtime_error("Cannot create capture manifest.");
    manifest << "file,view,lighting,quality,width,height,eye_x,eye_y,eye_z,yaw,pitch,forward_x,forward_y,forward_z,submitted,visible,culled,shadow_items,triangles,lod0,lod1,lod2,time_seconds,fov_radians,aspect_ratio,near_plane,far_plane,content,general_store,forest_pilot_trees,color_draws,shadow_draws,shadow_triangles,blended_items\n";
    const std::vector<std::pair<View, LightingPreset>> allViews{{
        {kMainStreet, LightingPreset::Daylight}, {kMainStreet, LightingPreset::GoldenHour},
        {kElevated, LightingPreset::GoldenHour}, {kRiver, LightingPreset::GoldenHour},
        {kPanorama, LightingPreset::GoldenHour}, {kBridge, LightingPreset::GoldenHour},
        {kCommunity, LightingPreset::GoldenHour},
        {kResidential, LightingPreset::GoldenHour}, {kCommercial, LightingPreset::GoldenHour},
        {kVegetation, LightingPreset::GoldenHour}, {kTownMap, LightingPreset::GoldenHour},
        {kAnnex, LightingPreset::GoldenHour}, {kCorner, LightingPreset::GoldenHour},
        {kBridgeSouth, LightingPreset::GoldenHour}, {kBridgeNorth, LightingPreset::GoldenHour},
        {kBridgeInside, LightingPreset::GoldenHour}, {kBridgeSide, LightingPreset::GoldenHour},
        {kBridgeElevated, LightingPreset::GoldenHour},
        {kStoreFront, LightingPreset::GoldenHour}, {kStoreFront, LightingPreset::Daylight},
        {kStoreEntry, LightingPreset::GoldenHour}, {kStoreThreeQuarter, LightingPreset::GoldenHour},
         {kForestNear, LightingPreset::GoldenHour}, {kForestNear, LightingPreset::Daylight},
         {kForestMid, LightingPreset::GoldenHour}, {kForestPanorama, LightingPreset::GoldenHour},
         {kTreeCloseup, LightingPreset::GoldenHour}, {kTreeCloseup, LightingPreset::Daylight},
          {kFernCloseup, LightingPreset::GoldenHour}, {kRockCloseup, LightingPreset::GoldenHour},
          {kForestGroundCloseup, LightingPreset::GoldenHour},
          {kTerrainPbrPatchCloseup, LightingPreset::GoldenHour},
      }};
    std::vector<std::pair<View, LightingPreset>> views;
    for (const auto& entry : allViews) {
        if (options.views.empty() || std::find(options.views.begin(), options.views.end(), entry.first.name) != options.views.end()) {
            views.push_back(entry);
        }
    }
    if (views.empty()) throw std::invalid_argument("--views selected no known capture view.");
    game.SetVisualQuality(VisualQuality::High);
    for (const auto& [view, lighting] : views) {
        Poll(application);
        game.SetLightingPreset(lighting);
        AshValleyVisualAccess::SetTime(game, 5);
        SetView(game, view);
        AshValleyVisualAccess::ResetLodHistory(game);
        LogBridgeDirection(view, log);
        const auto prepared = game.PrepareFrame();
        const auto capture = RendererTestAccess::Capture(application.Renderer(), config.clearColor,
            prepared.items, *prepared.frame, *prepared.lighting);
        const std::string filename = std::string(view.name) + (lighting == LightingPreset::Daylight ? "-daylight.ppm" : "-golden.ppm");
        WritePpm(capture, options.output / filename);
        const auto stats = application.Renderer().Stats();
        const auto environment = game.EnvironmentStats();
        manifest << filename << ',' << view.name << ',' << LightingName(lighting) << ",High,"
            << capture.width << ',' << capture.height << ',' << view.eye.x << ',' << view.eye.y << ',' << view.eye.z
            << ',' << view.yaw << ',' << view.pitch;
        const auto forward = Forward(view);
        manifest << ',' << forward.x << ',' << forward.y << ',' << forward.z << ',' << stats.submittedItems << ',' << stats.visibleItems << ','
            << stats.culledItems << ',' << stats.shadowItems << ',' << stats.colorTriangles;
        for (const auto count : environment.lodItems) manifest << ',' << count;
        manifest<<",5,"<<DirectX::XM_PI/3<<','<<1920.0/1080<<",0.1,"<<QualitySettings(VisualQuality::High).farPlane;
        manifest << ',' << (options.legacyContent ? "legacy" : options.proceduralStore ? "v3-store-control"
            : options.proceduralForest ? "v3-forest-control" : options.externalMaple ? "v3-external-maple" : "v3") << ','
            << (game.GeneralStore().mode == GeneralStoreMode::Authored ? "authored" : "procedural") << ','
            << game.ForestPilot().replacedTrees << ',' << stats.colorDrawCalls << ',' << stats.shadowDrawCalls << ','
            << stats.shadowTriangles << ',' << stats.blendedItems;
        manifest << '\n';
        CheckDebug(application.Renderer(), log, filename);
        std::cout << "Captured " << filename << ": 1920x1080, " << stats.visibleItems << " visible submissions.\n";
    }
    if (!manifest) throw std::runtime_error("Failed while writing capture manifest.");
}

void Benchmark(AshValleyGame& game,Application& app,const RuntimeConfig& config,const Options& options,std::ostream& log) {
    const std::array<GpuBenchmarkView,9> views{{
        {kMainStreet.name,kMainStreet.eye,kMainStreet.yaw,kMainStreet.pitch},
        {kElevated.name,kElevated.eye,kElevated.yaw,kElevated.pitch},
        {kRiver.name,kRiver.eye,kRiver.yaw,kRiver.pitch},
        {kStoreFront.name,kStoreFront.eye,kStoreFront.yaw,kStoreFront.pitch},
        {kStoreEntry.name,kStoreEntry.eye,kStoreEntry.yaw,kStoreEntry.pitch},
        {kForestNear.name,kForestNear.eye,kForestNear.yaw,kForestNear.pitch},
        {kForestMid.name,kForestMid.eye,kForestMid.yaw,kForestMid.pitch},
        {kForestPanorama.name,kForestPanorama.eye,kForestPanorama.yaw,kForestPanorama.pitch},
        {kTreeCloseup.name,kTreeCloseup.eye,kTreeCloseup.yaw,kTreeCloseup.pitch}}};
    RunGpuBenchmark(game,app,config,options.profiling,views,log);
}

void Hardware(std::ostream& log) {
    std::array<int, 4> registers{};
    __cpuid(registers.data(), static_cast<int>(0x80000000u));
    if (static_cast<unsigned>(registers[0]) >= 0x80000004u) {
        std::array<char, 49> brand{};
        for (unsigned leaf = 0; leaf < 3; ++leaf) {
            __cpuid(registers.data(), static_cast<int>(0x80000002u + leaf));
            std::memcpy(brand.data() + leaf * 16, registers.data(), 16);
        }
        log << "CPU model: " << brand.data() << '\n';
    }
    char* identifier = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&identifier, &length, "PROCESSOR_IDENTIFIER") == 0 && identifier) {
        log << "CPU identifier: " << identifier << '\n';
        std::free(identifier);
    }
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        log << "Physical memory GiB: " << static_cast<double>(memory.ullTotalPhys) / (1024.0 * 1024 * 1024) << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "AshValleyVisualAudit --output DIR [--frames N] [--warmup N] "
                "[--capture-only | --benchmark-only] [--mode presented|offscreen|serialized] "
                "[--vsync on|off] [--quality all|low|medium|high] [--view all|main-street|elevated-survey|river-road] "
                  "[--empty] [--cap-hz N] [--legacy-content] [--procedural-store] [--procedural-forest] [--external-maple] [--professional-nature] [--professional-terrain] [--professional-water] [--views a,b,...] [--dump-vegetation]\n"
                "Defaults: 240 measured frames, 40 warmup frames; "
                "14 captures and 9 benchmark cases at 1920x1080 with VSync off.\n";
            return EXIT_SUCCESS;
        }
        const auto options = Parse(argc, argv);
        std::filesystem::create_directories(options.output);
        std::ofstream log(options.output / "runtime-hardware.log");
        if (!log) throw std::runtime_error("Cannot create runtime log.");
        log << "Ash Valley " << kAshValleyVersionLabel << " offline visual audit\n1920x1080; fixed simulation dt 1/60; benchmark visual time fixed at 5s\n"
            << "CPU full frame includes event/input polling, asset hot reload, Tick, PrepareFrame, RenderFrame and Present.\n"
            << "GPU elapsed timeline, NOT physical busy time; every completion retained and associated by source ID.\n"
            << "Capture readbacks and file writes are excluded from measured benchmark intervals.\n"
            << "Survey cameras are offline QA overrides, not playable flight controls.\n";
        Hardware(log);
        Logger logger(log);
        RuntimeConfig config;
        config.width = 1920; config.height = 1080; config.vsync = options.profiling.vsync;
        TempDirectory temporary;
        Application application(logger, config);
        ContentOptions content;
        content.forceProceduralGeneralStore = options.legacyContent || options.proceduralStore;
        content.disableForestPilot = options.legacyContent || options.proceduralForest;
        content.enableExternalMaplePilot = options.externalMaple;
        content.enableProfessionalNature = options.professionalNature;
        content.enableProfessionalTerrain = options.professionalTerrain;
        content.enableProfessionalWater = options.professionalWater;
        AshValleyGame game(logger, application, temporary.Path() / "unused-audit-save.avs",
            VisualQuality::High, LightingPreset::GoldenHour, content);
        const auto& store = game.GeneralStore();
        if (!content.forceProceduralGeneralStore && store.mode!=GeneralStoreMode::Authored)
            throw std::runtime_error("Production visual audit rejected an unexpected General Store fallback: "+store.reason);
        if (!content.disableForestPilot && (game.ForestPilot().variantsLoaded!=6 || game.ForestPilot().replacedTrees<6
                || game.ForestPilot().replacedTrees>12 || !game.ForestPilot().reason.empty()))
            throw std::runtime_error("Production visual audit rejected incomplete forest pilot: "+game.ForestPilot().reason);
        const auto& maple = game.ExternalMaplePilot();
        if (options.externalMaple && (maple.mode != ExternalMaplePilotMode::Authored || maple.replacedTrees == 0)) {
            throw std::runtime_error("External Maple audit rejected a fallback (" + std::to_string(maple.replacedTrees)
                + " grove maples replaced): " + maple.reason);
        }
        log << "Content: " << (options.legacyContent ? "legacy (pre-V3 offline comparison)" : "production V3")
            << "; professional water " << (content.enableProfessionalWater ? "ENABLED (breakup .04)" : "disabled")
            << "; General Store " << (store.mode == GeneralStoreMode::Authored ? "AUTHORED " + store.source
                + " (" + std::to_string(store.parts) + " parts, " + std::to_string(store.triangles) + " triangles)"
                : "PROCEDURAL FALLBACK: " + store.reason)
            << "; forest pilot " << game.ForestPilot().replacedTrees << " authored trees of "
            << game.ForestPilot().candidateTrees << " candidates"
            << (game.ForestPilot().reason.empty() ? std::string() : " (" + game.ForestPilot().reason + ")") << '\n';
        log << "External Maple pilot: " << (options.externalMaple ? "requested; " : "disabled; ")
            << (maple.mode == ExternalMaplePilotMode::Authored ? "AUTHORED" :
                maple.mode == ExternalMaplePilotMode::Fallback ? "FALLBACK" : "DISABLED")
            << "; source=" << maple.source << "; variants=" << maple.variantsLoaded << "; lod meshes=" << maple.lodsLoaded
            << "; grove maples replaced=" << maple.replacedTrees
            << (maple.reason.empty() ? std::string() : "; reason=" + maple.reason) << '\n';
        std::cout << "General Store: " << (store.mode == GeneralStoreMode::Authored ? "authored" : "procedural fallback")
            << "; forest pilot trees: " << game.ForestPilot().replacedTrees
            << "; external Maple: " << (options.externalMaple ? (maple.mode == ExternalMaplePilotMode::Authored ? "authored" : "fallback") : "disabled") << '\n';
        if (options.dumpVegetation) {
            std::ofstream plan(options.output / "vegetation-plan.csv");
            plan << "index,species,x,y,z,height,width_scale,yaw,biome,variant\n";
            const auto vegetation = vegetation::BuildPlan();
            for (std::size_t i = 0; i < vegetation.trees.size(); ++i) {
                const auto& tree = vegetation.trees[i];
                plan << i << ',' << static_cast<int>(tree.species) << ',' << tree.position.x << ',' << tree.position.y << ','
                    << tree.position.z << ',' << tree.height << ',' << tree.widthScale << ',' << tree.yaw << ','
                    << static_cast<int>(tree.biome) << ',' << tree.variant << '\n';
            }
            if (!plan) throw std::runtime_error("Cannot write vegetation-plan.csv.");
            std::cout << "Vegetation plan: " << vegetation.trees.size() << " trees written.\n";
        }
        log << "Profiling mode=" << options.profiling.mode << "; VSync=" << config.vsync
            << "; requested CPU cap Hz=" << options.profiling.capHz << "; empty=" << options.profiling.empty << '\n';
        const auto swap=RendererTestAccess::SwapChainDescription(application.Renderer());
        const auto output=RendererTestAccess::OutputDescription(application.Renderer());
        DEVMODEW display{};display.dmSize=sizeof(display);
        log << "Swap chain: effect="<<swap.SwapEffect<<" buffers="<<swap.BufferCount<<" flags="<<swap.Flags<<'\n';
        if(EnumDisplaySettingsW(output.DeviceName,ENUM_CURRENT_SETTINGS,&display))log<<"Containing output refresh Hz="<<display.dmDisplayFrequency<<'\n';
        DWM_TIMING_INFO dwm{};dwm.cbSize=sizeof(dwm);
        const auto dwmResult=DwmGetCompositionTimingInfo(nullptr,&dwm);
        log<<"DwmGetCompositionTimingInfo HRESULT="<<dwmResult;
        if(SUCCEEDED(dwmResult))log<<" desktop rate="<<dwm.rateRefresh.uiNumerator<<'/'<<dwm.rateRefresh.uiDenominator
            <<" QPC refresh period="<<dwm.qpcRefreshPeriod;
        log<<'\n';
        CheckDebug(application.Renderer(), log, "initialization");
        LogVideoMemory(application.Renderer(), log, "content loaded");
        if (options.capture && !(options.dumpVegetation && options.views.empty() && !options.benchmark))
            CaptureViews(game, application, config, options, log);
        if (options.benchmark) Benchmark(game, application, config, options, log);
        LogVideoMemory(application.Renderer(), log, "after captures/benchmark");
        log << "Audit completed successfully; no user save path was opened.\n";
        std::cout << "Visual audit complete: " << options.output.string() << '\n';
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: Ash Valley visual audit: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
