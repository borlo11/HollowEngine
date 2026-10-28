#include "Game/AshValleyGame.h"
#include "Game/TownPlan.h"
#include "Game/TownDetailPlan.h"
#include "AshValleyVisualAccess.h"
#include "Game/ForestPilot.h"
#include "Engine/Core/Logger.h"
#include "RendererTestAccess.h"
#include "TestFiles.h"
#include "TestSupport.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <sstream>

using namespace hollow;
using namespace hollow::game;
using namespace hollow::test;

namespace {
constexpr std::array<float, 4> kSky{.30f, .38f, .43f, 1.0f};

void Walk(AshValleyGame& game, int steps, float forward, float right) {
    ValleyInput input;
    input.forward = forward;
    input.right = right;
    for (int step = 0; step < steps; ++step) game.Tick(1.0 / 60.0, input);
}

void Interact(AshValleyGame& game) {
    ValleyInput input;
    input.interact = true;
    game.Tick(1.0 / 60.0, input);
}

void WriteCapture(const CapturedFrame& capture, const std::filesystem::path& file) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output << "P6\n" << capture.width << ' ' << capture.height << "\n255\n";
    for (std::size_t offset = 0; offset < capture.rgba.size(); offset += 4) {
        output.write(reinterpret_cast<const char*>(capture.rgba.data() + offset), 3);
    }
    Require(output.good(), "preview saved");
}
}

HOLLOW_TEST(ValleyRuntime_WalksEntireRouteAndRestoresActualGameAndCamera) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync = false;
    Application application(logger, config);
    const auto save = temporary.Path() / "Saves" / "quicksave.avs";
    AshValleyGame game(logger, application, save);
    RequireEqual(game.State().zone, ashvalley::Zone::OldRoute19, "separate valley runtime starts at the outpost");
    Interact(game);
    Require(!game.State().objectives[0], "cannot interact from spawn eight meters away");

    // Stay beside the objective pedestals, walking through the same static scene as the player.
    Walk(game, 22, 0, 1);
    Walk(game, 112, 1, 0);
    Interact(game);
    Require(game.State().objectives[0], "first beacon reachable by walking");
    Require(game.State().inventory[0] && game.State().inventory[1], "lantern and radio are acquired");
    RequireOk(game.SaveGame());
    Require(std::filesystem::is_regular_file(save), "first save creates its missing directory");
    const auto saved = game.State();

    for (std::size_t site = 1; site < 5; ++site) {
        const auto destination = ashvalley::ValleyWorld::InteractionPosition(site);
        for (int step = 0; step < 400 && game.State().playerPosition[2] < destination[2] - 1.45f; ++step) {
            Walk(game, 1, 1, 0);
        }
        RequireNear(game.State().playerPosition[2], destination[2] - 1.45f, .1, "route remains unobstructed");
        Interact(game);
        Require(game.State().objectives[site], "next zone objective reachable and completable");
    }
    RequireEqual(game.State().zone, ashvalley::Zone::FirewatchSummit, "last physical zone reached");
    Require(game.Status().find("route completed") != std::string::npos, "completion is visible to the player");
    const auto finalView = game.PrepareFrame();
    Require(finalView.items.size() > 80, "authored valley is submitted to the actual renderer");
    Require(application.Renderer().RenderFrame(kSky, finalView.items, *finalView.frame, *finalView.lighting), "completed route renders");
    const auto noticeboard = application.Assets().LoadModel("Models/AshValley/ranger_noticeboard.obj");
    Require(noticeboard.HasValue(), "Blender noticeboard loaded without fallback");
    Require(noticeboard.Value()->Parts().size() >= 8, "Blender model retains its eight diffuse material parts");
    for (const auto& part : noticeboard.Value()->Parts()) {
        Require(std::any_of(finalView.items.begin(), finalView.items.end(), [&](const auto& item) {
            return item.mesh == part.mesh;
        }), "every imported Blender mesh is submitted by the actual game");
    }

    RequireOk(game.LoadGame());
    RequireEqual(game.State().objectives, saved.objectives, "load restores actual progression");
    RequireEqual(game.State().inventory, saved.inventory, "load restores inventory");
    RequireEqual(game.State().playerPosition, saved.playerPosition, "load restores authoritative player pose");
    RequireNear(game.ViewCamera().Position().z, saved.playerPosition[2], .001, "camera follows restored body");
    Walk(game, 1, 0, 0);
    RequireNear(game.State().playerPosition[2], saved.playerPosition[2], .001, "old velocity is not restored");

    // Read back an actual rendered frame, with shadows, rather than only checking scene metadata.
    const auto view = game.PrepareFrame();
    const auto capture = RendererTestAccess::Capture(application.Renderer(), kSky, view.items, *view.frame, *view.lighting);
    const auto skyOnly = RendererTestAccess::Capture(application.Renderer(), kSky, {}, *view.frame, *view.lighting);
    std::size_t visible = 0;
    for (std::size_t i = 0; i < capture.rgba.size(); i += 4) {
        if (capture.rgba[i] != skyOnly.rgba[i] || capture.rgba[i + 1] != skyOnly.rgba[i + 1]
                || capture.rgba[i + 2] != skyOnly.rgba[i + 2]) ++visible;
    }
    Require(visible > static_cast<std::size_t>(capture.width) * capture.height / 4, "valley geometry fills a meaningful part of the screen");
    bool debugLayer = false;
    Require(RendererTestAccess::TakeDebugMessages(application.Renderer(), debugLayer).empty(), "no Direct3D warning or error from the real valley");

    // Optional artifact for visual inspection, never used by normal tests or the shipped game.
    char* preview = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&preview, &length, "HOLLOW_VALLEY_PREVIEW") == 0 && preview != nullptr) {
        const std::filesystem::path path(preview);
        std::free(preview);
        WriteCapture(capture, path);
        ashvalley::ValleyWorld survey;
        Require(survey.SetPlayerPose({0, .9f, 9.5f}, 0), "bridge survey pose");
        RequireOk(survey.SaveToFile(save));
        RequireOk(game.LoadGame());
        const auto bridgeView = game.PrepareFrame();
        WriteCapture(RendererTestAccess::Capture(application.Renderer(), kSky,
            bridgeView.items, *bridgeView.frame, *bridgeView.lighting), path.parent_path() / (path.stem().string() + "-bridge.ppm"));
        Require(survey.SetPlayerPose({0, .9f, -11.0f}, .44f), "outpost survey pose");
        RequireOk(survey.SaveToFile(save));
        RequireOk(game.LoadGame());
        const auto outpostView = game.PrepareFrame();
        WriteCapture(RendererTestAccess::Capture(application.Renderer(), kSky,
            outpostView.items, *outpostView.frame, *outpostView.lighting), path.parent_path() / (path.stem().string() + "-outpost.ppm"));
        Require(survey.SetPlayerPose({-51,.9f,-14},1.57079633f),"Main Street survey pose");
        RequireOk(survey.SaveToFile(save));
        RequireOk(game.LoadGame());
        const auto townView=game.PrepareFrame();
        WriteCapture(RendererTestAccess::Capture(application.Renderer(),kSky,townView.items,*townView.frame,*townView.lighting),
            path.parent_path()/(path.stem().string()+"-main-street.ppm"));
        Require(survey.SetPlayerPose({-5,22,-33},.12f),"town panorama survey pose");
        RequireOk(survey.SaveToFile(save));
        RequireOk(game.LoadGame());
        ValleyInput down;
        down.mouseY=230;
        game.Tick(0,down);
        const auto panorama=game.PrepareFrame();
        WriteCapture(RendererTestAccess::Capture(application.Renderer(),kSky,panorama.items,*panorama.frame,*panorama.lighting),
            path.parent_path()/(path.stem().string()+"-panorama.ppm"));
    }
}

HOLLOW_TEST(ValleyRuntime_CorruptAndOutOfBoundsLoadsLeaveLiveWorldUntouched) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync = false;
    Application application(logger, config);
    const auto path = temporary.Path() / "save.avs";
    AshValleyGame game(logger, application, path);
    Walk(game, 10, 1, 0);
    const auto before = game.State();
    temporary.Write("save.avs", "zone=4 objectives=broken");
    Require(!game.LoadGame(), "malformed data rejected");
    RequireEqual(game.State().playerPosition, before.playerPosition, "malformed file leaves player in place");
    RequireEqual(game.State().objectives, before.objectives, "malformed file leaves progress intact");

    ashvalley::ValleyWorld outside;
    Require(outside.SetPlayerPose({160.0f, .9f, 0.0f}, 0), "syntactically valid world pose");
    RequireOk(outside.SaveToFile(path));
    RequireError(game.LoadGame(), ErrorCode::CorruptData, "outside the playable valley");
    RequireEqual(game.State().playerPosition, before.playerPosition, "off-map load does not teleport live body");
    Walk(game, 1, 0, 0);
    RequireNear(game.State().playerPosition[2], before.playerPosition[2], .001, "live physics remains usable after rejected load");
}

HOLLOW_TEST(ValleyRuntime_SaveAtThePhysicalBoundaryCanBeLoaded) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync = false;
    Application application(logger, config);
    const auto save=temporary.Path()/"save.avs";
    AshValleyGame game(logger, application, save);
    ashvalley::ValleyWorld nearBoundary;
    Require(nearBoundary.SetPlayerPose({58.8f,.9f,110},0),"new boundary approach");
    RequireOk(nearBoundary.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game, 80, 0, 1);
    RequireNear(game.State().playerPosition[0], 59.6, .02, "player stops at expanded valley boundary");
    const auto saved = game.State().playerPosition;
    RequireOk(game.SaveGame());
    Walk(game, 30, 0, -1);
    RequireOk(game.LoadGame());
    RequireEqual(game.State().playerPosition, saved, "every reachable boundary position is loadable");
}

HOLLOW_TEST(ValleyRuntime_CreekBedPoseRemainsSaveableAfterFallingOffBridge) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync = false;
    Application application(logger, config);
    const auto save = temporary.Path() / "save.avs";
    AshValleyGame game(logger, application, save);
    ashvalley::ValleyWorld atCreek;
    Require(atCreek.SetPlayerPose({4, .9f, 16}, 0), "pose beside the bridge");
    RequireOk(atCreek.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game, 90, 0, 0);
    RequireNear(game.State().playerPosition[1], 0.0, .02, "creek bed is below the bridge and supports the player");
    const auto saved = game.State().playerPosition;
    RequireOk(game.SaveGame());
    RequireOk(game.LoadGame());
    RequireEqual(game.State().playerPosition, saved, "new lower terrain positions roundtrip on disk");
}

HOLLOW_TEST(ValleyRuntime_RealDoorwaysCanBeEnteredOnFoot) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync = false;
    Application application(logger, config);
    const auto save = temporary.Path() / "save.avs";
    AshValleyGame game(logger, application, save);
    ashvalley::ValleyWorld approach;
    Require(approach.SetPlayerPose({4.64f, .9f, -2.8f}, 0), "outpost door approach");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game, 60, 1, 0);
    Require(game.State().playerPosition[2] > .5f, "player walks through the outpost door and porch");
    Require(approach.SetPlayerPose({-8.4f, .9f, 28.5f}, 0), "homestead door approach");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game, 60, 1, 0);
    Require(game.State().playerPosition[2] > 31.8f, "player walks through the homestead door and porch");
}

HOLLOW_TEST(ValleyRuntime_MainStreetAndBothNeighborhoodBridgesAreTraversable) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync=false;
    Application application(logger,config);
    const auto save=temporary.Path()/"save.avs";
    AshValleyGame game(logger,application,save);
    ashvalley::ValleyWorld approach;
    Require(approach.SetPlayerPose({-53,.9f,-14},1.57079633f),"Main Street west end");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game,1830,1,0);
    Require(game.State().playerPosition[0]>52.0f,"walk whole Main Street without barriers or parked vehicles blocking lane");
    for (float x : {-34.0f,34.0f}) {
        for (float offset : {-3.7f,0.0f,3.7f}) {
            Require(approach.SetPlayerPose({x+offset,.9f,7},0),"road and sidewalk bridge approaches");
            RequireOk(approach.SaveToFile(save));
            RequireOk(game.LoadGame());
            Walk(game,300,1,0);
            Require(game.State().playerPosition[2]>24.0f,"bridge connects both banks on road and both sidewalks");
            RequireNear(game.State().playerPosition[1],.9,.02,"bridge keeps walking player above the creek");
        }
    }
}

HOLLOW_TEST(ValleyRuntime_NewTownDoorwaysAndRemoteSavesWork) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync=false;
    Application application(logger,config);
    const auto save=temporary.Path()/"save.avs";
    AshValleyGame game(logger,application,save);
    ashvalley::ValleyWorld approach;
    Require(approach.SetPlayerPose({-44,.9f,-9.5f},0),"general store entry approach");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game,65,1,0);
    Require(game.State().playerPosition[2]>-6.0f,"wide storefront door is genuinely open to the player");
    Require(approach.SetPlayerPose({34,.9f,106},0),"new northern neighborhood save location");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Require(game.Status().find("Cedar Lane")!=std::string::npos,"new neighborhood has visible location name");
    RequireOk(game.SaveGame());
    const auto position=game.State().playerPosition;
    Walk(game,10,0,1);
    RequireOk(game.LoadGame());
    RequireEqual(game.State().playerPosition,position,"remote expanded-area save restores exact live position");
}

HOLLOW_TEST(ValleyRuntime_EveryRetainedTownEntranceAndVisualPresetPreservesTheLiveGame) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync=false;
    Application application(logger,config);
    const auto save=temporary.Path()/"entrances.avs";
    AshValleyGame game(logger,application,save);
    ashvalley::ValleyWorld approach;
    for (const auto& site:town::Buildings()) {
        const float localX=site.kind==town::BuildingKind::House?-.2f*site.size.x:0;
        const float localZ=-.5f*site.size.z-2;
        const float sine=std::sin(site.yaw),cosine=std::cos(site.yaw);
        Require(approach.SetPlayerPose({site.position.x+cosine*localX+sine*localZ,.9f,
            site.position.z-sine*localX+cosine*localZ},site.yaw),"retained building entrance approach");
        RequireOk(approach.SaveToFile(save));
        RequireOk(game.LoadGame());
        Walk(game,70,1,0);
        const auto p=game.State().playerPosition;
        const float entered=sine*(p[0]-site.position.x)+cosine*(p[2]-site.position.z);
        Require(entered>-.5f*site.size.z+.6f,"controller enters "+std::string(site.name));
    }
    const auto state=game.State();
    for (const auto quality:{VisualQuality::Low,VisualQuality::Medium,VisualQuality::High}) {
        game.SetVisualQuality(quality);
        for (const auto preset:{LightingPreset::Daylight,LightingPreset::GoldenHour}) {
            game.SetLightingPreset(preset);
            const auto view=game.PrepareFrame();
            Require(application.Renderer().RenderFrame(kSky,view.items,*view.frame,*view.lighting),"quality and lighting combination renders");
        }
    }
    RequireEqual(game.State().playerPosition,state.playerPosition,"visual settings never teleport player");
    RequireEqual(game.State().objectives,state.objectives,"visual settings preserve progression");
    bool debugLayer=false;
    Require(RendererTestAccess::TakeDebugMessages(application.Renderer(),debugLayer).empty(),"preset and shadow-quality changes leave no GPU warnings");
}

HOLLOW_TEST(ValleyRuntime_TownMapInteractionHasRealProximityAndPreservesSaveProgress) {
    TempDirectory temporary;
    std::ostringstream log;
    Logger logger(log);
    RuntimeConfig config;
    config.vsync=false;
    Application application(logger,config);
    const auto save=temporary.Path()/"town-map.avs";
    AshValleyGame game(logger,application,save);
    ashvalley::ValleyWorld approach;
    const auto board=town_detail::kTownMapPosition;
    Require(approach.SetPlayerPose({board.x,.9f,board.z-1.6f},0),"map front approach");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Require(game.Status().find("E: read town map")!=std::string::npos,"map offers actual contextual interaction");
    const auto objectives=game.State().objectives;
    Interact(game);
    Require(game.Status().find("TOWN MAP: Riverbend")!=std::string::npos,"E reads real district directions");
    Require(game.Status().find("Cedar Lane - east bridge")!=std::string::npos,"route is useful to exploration");
    RequireEqual(game.State().objectives,objectives,"map does not advance unrelated quest objectives");
    RequireOk(game.SaveGame());
    RequireOk(game.LoadGame());
    RequireEqual(game.State().objectives,objectives,"existing save remains compatible after map use");
    Walk(game,35,1,0);
    Require(game.State().playerPosition[2]<board.z-.35f,"map board has an actual collider");
    // Clear the notice, then a rear approach must not offer or read a front-facing board.
    Require(approach.SetPlayerPose({board.x,.9f,board.z+1.5f},0),"map rear approach");
    RequireOk(approach.SaveToFile(save));
    RequireOk(game.LoadGame());
    Walk(game,750,0,0);
    Require(game.Status().find("E: read town map")==std::string::npos,"map cannot be read through its back");
    Interact(game);
    Require(game.Status().find("TOWN MAP:")==std::string::npos,"rear interaction rejected");
}

HOLLOW_TEST(ValleyRuntime_AuthoredContentIsActuallyDrawnAndFallbackPreservesEntryCollision) {
    std::array<CapturedFrame,2> captures;
    std::array<std::array<float,3>,2> entered{};
    std::array<std::size_t,2> transparent{};
    for (std::size_t mode=0;mode<2;++mode) {
        TempDirectory temporary;
        std::ostringstream log;
        Logger logger(log);
        RuntimeConfig config;
        config.width=640;config.height=360;config.vsync=false;
        Application application(logger,config);
        const bool legacy=mode==1;
        const auto save=temporary.Path()/"authored-entry.avs";
        AshValleyGame game(logger,application,save,VisualQuality::High,LightingPreset::GoldenHour,{legacy,legacy});
        if (!legacy) {
            Require(game.GeneralStore().mode==GeneralStoreMode::Authored,"production really places the authored store");
            Require(game.GeneralStore().reason.empty(),"no hidden store fallback");
            RequireEqual(game.GeneralStore().parts,std::size_t{16},"all sixteen authored material groups placed");
            Require(game.GeneralStore().triangles>0,"store has uploaded geometry");
            const auto selected=forest_pilot::SelectPilotTrees(vegetation::BuildPlan());
            RequireEqual(game.ForestPilot().replacedTrees,selected.size(),"all selected pilot trees actually replaced");
            RequireEqual(game.ForestPilot().variantsLoaded,std::size_t{6},"both silhouettes of every species load");
            Require(game.ForestPilot().reason.empty(),"no missing pilot asset or texture");
            const auto plan=vegetation::BuildPlan();
            for (const auto& pick:selected) {
                const auto& tree=plan.trees[pick.planIndex];
                for (std::size_t part=0;part<2;++part) {
                    const auto center=AshValleyVisualAccess::EnvironmentCenter(game,pick.planIndex*2+part);
                    RequireNear(center.y,tree.position.y+tree.height*.5f,1e-4,
                        "metre-authored models retain the planned mid-height LOD center");
                }
            }
        } else {
            Require(game.GeneralStore().mode==GeneralStoreMode::ProceduralFallback,"diagnostic switch uses real fallback");
            Require(!game.GeneralStore().reason.empty(),"fallback reason remains observable");
            RequireEqual(game.ForestPilot().replacedTrees,std::size_t{0},"comparison retains procedural forest");
        }
        AshValleyVisualAccess::SetTime(game,5);
        AshValleyVisualAccess::SetView(game,{-44,1.65f,-13.2f},0,.075f);
        AshValleyVisualAccess::ResetLodHistory(game);
        const auto frame=game.PrepareFrame();
        for (const auto& item:frame.items) if (item.material && item.material->Surface().alphaBlend) ++transparent[mode];
        captures[mode]=RendererTestAccess::Capture(application.Renderer(),kSky,frame.items,*frame.frame,*frame.lighting);
        ashvalley::ValleyWorld approach;
        Require(approach.SetPlayerPose({-44,.9f,-9},0),"valid store approach within existing save contract");
        RequireOk(approach.SaveToFile(save));RequireOk(game.LoadGame());
        Walk(game,90,1,0);
        entered[mode]=game.State().playerPosition;
        Require(entered[mode][2]>-6.3f,"same central entrance is physically passable");
        bool layer=false;
        Require(RendererTestAccess::TakeDebugMessages(application.Renderer(),layer).empty(),"authored/fallback capture has no D3D11 warnings");
    }
    Require(transparent[0]>transparent[1],"authored shop glazing reaches render submission");
    RequireEqual(captures[0].rgba.size(),captures[1].rgba.size(),"same exact capture dimensions");
    std::size_t changed=0;
    for (std::size_t i=0;i<captures[0].rgba.size();i+=4) {
        if (captures[0].rgba[i]!=captures[1].rgba[i] || captures[0].rgba[i+1]!=captures[1].rgba[i+1]
                || captures[0].rgba[i+2]!=captures[1].rgba[i+2]) ++changed;
    }
    // Visibility regression only: changing real content must affect this unobstructed camera.
    // The amount is not an artistic score or a substitute for the 1080p visual review.
    Require(changed>1000,"authored store visibly changes real GPU output instead of only loading an OBJ");
    for (std::size_t axis=0;axis<3;++axis) RequireNear(entered[0][axis],entered[1][axis],1e-5,"visual replacement preserves entry collision result");
}

int main(int argc, char** argv) {
    return RunAll("HollowAshValleyRuntimeTests", argc, argv);
}
