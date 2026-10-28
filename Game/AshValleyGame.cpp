#include "Game/AshValleyGame.h"
#include "Game/AshValleyVersion.h"
#include "Game/CubeGeometry.h"
#include "Game/TownPlan.h"
#include "Game/TownDetailPlan.h"

#include "Engine/Core/Logger.h"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace hollow::game {
namespace {
void Check(const Result<void>& result) {
    if (!result) throw std::runtime_error(result.GetError().Describe());
}
constexpr std::array<const char*, 5> kSiteLabels{
    "RANGER OUTPOST", "HOLLOW CREEK", "MILLER'S HOMESTEAD", "BLACKRIDGE SIDING", "FIREWATCH SUMMIT"};
}

AshValleyGame::AshValleyGame(Logger& logger, Application& application, std::filesystem::path savePath,
    VisualQuality quality,LightingPreset lighting,ContentOptions content)
    : logger_(logger), application_(application), content_(content), savePath_(std::move(savePath)) {
    actions_.bindings[0] = SDL_SCANCODE_SPACE;
    actions_.bindings[1] = SDL_SCANCODE_E;
    actions_.bindings[2] = SDL_SCANCODE_F5;
    actions_.bindings[3] = SDL_SCANCODE_F9;
    actions_.bindings[4] = SDL_SCANCODE_F6;
    actions_.bindings[5] = SDL_SCANCODE_F7;
    quality_=quality;
    lightingPreset_=lighting;
    BuildValley();
    lighting_=EnvironmentLighting(lightingPreset_,quality_);
    application_.Renderer().SetFrustumCullingEnabled(true);
    Check(application_.Renderer().SetPostProcess({true, 0.0f, 1.0f, true}));
    SyncState();
    RefreshPresentation();
    logger_.Info("Ash Valley " + std::string(kAshValleyVersionLabel)
        + ": WASD walk, mouse look, Space jump, E interact, F5 save, F9 load.");
}

EntityId AshValleyGame::Box(std::string name, DirectX::XMFLOAT3 position, DirectX::XMFLOAT3 size,
                          MaterialHandle material, bool solid) {
    EntityDesc description;
    description.name = std::move(name);
    description.transform.position = position;
    description.transform.scale = {size.x / 1.5f, size.y / 1.5f, size.z / 1.5f};
    description.mesh = cube_;
    description.material = std::move(material);
    const EntityId id = scene_.Create(description).Value();
    if (solid) Check(physics_.AddStaticCollider(id, {{0, 0, 0}, {.75f, .75f, .75f}}));
    return id;
}

void AshValleyGame::Update(double deltaSeconds) {
    const auto& input = application_.InputState();
    actions_.Update(input);
    ValleyInput controls;
    controls.forward = (input.IsKeyDown(SDL_SCANCODE_W) ? 1.0f : 0.0f) - (input.IsKeyDown(SDL_SCANCODE_S) ? 1.0f : 0.0f);
    controls.right = (input.IsKeyDown(SDL_SCANCODE_D) ? 1.0f : 0.0f) - (input.IsKeyDown(SDL_SCANCODE_A) ? 1.0f : 0.0f);
    controls.mouseX = input.MouseDeltaX();
    controls.mouseY = input.MouseDeltaY();
    controls.jump = actions_.Pressed(0);
    controls.interact = actions_.Pressed(1);
    controls.save = actions_.Pressed(2);
    controls.load = actions_.Pressed(3);
    controls.cycleLighting = actions_.Pressed(4);
    controls.cycleQuality = actions_.Pressed(5);
    Tick(deltaSeconds, controls);
}

void AshValleyGame::SyncState() {
    const auto body = player_.Body().Value();
    if (!world_.SetPlayerPose({body.position.x, body.position.y, body.position.z}, camera_.Yaw())) {
        throw std::runtime_error("Ash Valley player pose rejected.");
    }
    const auto eye = physics_.InterpolatedPosition(player_.Entity(), interpolationAlpha_).Value();
    camera_ = Camera({eye.x, eye.y + .65f, eye.z}, camera_.Yaw(), camera_.Pitch());
}

void AshValleyGame::Tick(double deltaSeconds, const ValleyInput& input) {
    if (input.cycleLighting) SetLightingPreset(lightingPreset_==LightingPreset::GoldenHour?LightingPreset::Daylight:LightingPreset::GoldenHour);
    if (input.cycleQuality) SetVisualQuality(quality_==VisualQuality::High?VisualQuality::Medium:
        quality_==VisualQuality::Medium?VisualQuality::Low:VisualQuality::High);
    if (std::isfinite(deltaSeconds) && deltaSeconds>0) visualTime_=std::fmod(visualTime_+deltaSeconds,3600.0);
    lighting_.timeSeconds=static_cast<float>(visualTime_);
    camera_.Look(input.mouseX, input.mouseY);
    const auto advanced = player_.Update(deltaSeconds, input.forward, input.right, camera_.Yaw(), input.jump);
    if (!advanced) throw std::runtime_error(advanced.GetError().Describe());
    interpolationAlpha_ = advanced.Value().alpha;
    SyncState();
    noticeSeconds_ = std::max(0.0, noticeSeconds_ - deltaSeconds);
    if (input.interact) {
        const bool changed = world_.Interact();
        const bool readingMap=!changed && town_detail::CanReadTownMap(world_.State().playerPosition);
        notice_ = changed ? "Objective completed" : readingMap
            ? "TOWN MAP: Riverbend - west bridge | Cedar Lane - east bridge | Community Hall - north green"
            : "Move near the next amber beacon and press E";
        noticeSeconds_ = readingMap?12.0:3.0;
        if (changed) logger_.Info("Ash Valley: objective completed in " + std::string(ashvalley::ValleyWorld::ZoneName(world_.State().zone)));
    }
    if (input.save || input.load) {
        const auto result = input.load ? LoadGame() : SaveGame();
        notice_ = result ? (input.load ? "Game loaded" : "Game saved") : result.GetError().Describe();
        noticeSeconds_ = 4.0;
        if (!result) logger_.Warning(notice_);
    }
    RefreshPresentation();
}

Result<void> AshValleyGame::SaveGame() {
    SyncState();
    std::error_code error;
    if (!savePath_.parent_path().empty()) {
        std::filesystem::create_directories(savePath_.parent_path(), error);
        if (error) return MakeError(ErrorCode::IoError, "Cannot create the save directory: " + error.message());
    }
    return world_.SaveToFile(savePath_);
}

Result<void> AshValleyGame::LoadGame() {
    // Validate the entire file and pose before touching the live world or physics body.
    ashvalley::ValleyWorld candidate;
    if (auto loaded = candidate.LoadFromFile(savePath_); !loaded) return loaded;
    const auto& state = candidate.State();
    const auto& p = state.playerPosition;
    if (!town::IsPlayablePose(p)) {
        return MakeError(ErrorCode::CorruptData, "Saved player position is outside the playable valley.");
    }
    if (auto moved = player_.Teleport({p[0], p[1], p[2]}); !moved) return moved;
    const float yaw = state.playerYaw;
    camera_ = Camera({p[0], p[1] + .65f, p[2]}, yaw, 0.0f);
    world_ = std::move(candidate);
    RefreshPresentation();
    return {};
}

void AshValleyGame::RefreshPresentation() {
    const auto& state = world_.State();
    std::size_t completed = 0;
    std::size_t nextObjective = markers_.size();
    for (std::size_t i = 0; i < markers_.size(); ++i) {
        Check(scene_.SetActive(markers_[i], !state.objectives[i]));
        if (state.objectives[i]) ++completed;
        else if (nextObjective == markers_.size()) nextObjective = i;
    }
    const auto district = town::DistrictName(state.playerPosition[0], state.playerPosition[2]);
    const auto location = district.empty() ? ashvalley::ValleyWorld::ZoneName(state.zone) : district;
    std::string title = "ASH VALLEY " + std::string(kAshValleyVersionLabel) + " | " + std::string(location)
        + " | " + std::to_string(completed) + "/5 | ";
    if (town_detail::CanReadTownMap(state.playerPosition)) {
        title += "E: read town map";
    } else if (completed == markers_.size()) {
        title += "Transmitter active - route completed";
    } else {
        const auto p = ashvalley::ValleyWorld::InteractionPosition(nextObjective);
        const float dx = p[0] - state.playerPosition[0];
        const float dz = p[2] - state.playerPosition[2];
        const auto meters = static_cast<int>(std::ceil(std::sqrt(dx * dx + dz * dz)));
        title += "E: " + std::string(kSiteLabels[nextObjective]) + " (" + std::to_string(meters) + " m)";
    }
    title += " | F5 save / F9 load";
    title += " | "+std::string(LightingName(lightingPreset_))+" / "+std::string(QualityName(quality_));
    if (noticeSeconds_ > 0.0) title += " | " + notice_;
    if (title != status_) {
        status_ = std::move(title);
        application_.SetWindowTitle(status_);
    }
    DirectX::XMStoreFloat4x4(&frame_.view, camera_.View());
    DirectX::XMStoreFloat4x4(&frame_.projection, DirectX::XMMatrixPerspectiveFovLH(
        DirectX::XM_PI / 3.0f, application_.Renderer().AspectRatio(), .1f, QualitySettings(quality_).farPlane));
}

FrameView AshValleyGame::PrepareFrame() {
    // Resize may happen between updates and frame preparation.
    DirectX::XMStoreFloat4x4(&frame_.projection, DirectX::XMMatrixPerspectiveFovLH(
        DirectX::XM_PI / 3.0f, application_.Renderer().AspectRatio(), .1f, QualitySettings(quality_).farPlane));
    const auto base=scene_.BuildRenderItems();
    preparedItems_.assign(base.begin(),base.end());
    environmentStats_={};
    const auto settings=QualitySettings(quality_);
    const auto eye=camera_.Position();
    for (auto& item:environment_) {
        const float fraction=item.layer==1?settings.groundCoverFraction:item.layer==2?settings.remoteForestFraction:1.0f;
        if (item.density>=fraction) { ++environmentStats_.densityRejected;continue; }
        const float distance=std::sqrt((eye.x-item.center.x)*(eye.x-item.center.x)
            +(eye.y-item.center.y)*(eye.y-item.center.y)+(eye.z-item.center.z)*(eye.z-item.center.z));
        const float limit=item.layer==1?settings.groundCoverDistance:settings.forestDistance;
        if (distance>limit) { ++environmentStats_.distanceRejected;continue; }
        const unsigned level=SelectEnvironmentLod(distance,settings.nearTreeDistance,settings.midTreeDistance,item.previousLevel);
        item.previousLevel=level;
        if (!item.meshes[level]) continue;
        preparedItems_.push_back({item.meshes[level],item.world,item.materials[level]});
        ++environmentStats_.lodItems[level];
    }
    queue_.Collect(preparedItems_);
    return {queue_.Items(), &frame_, &lighting_};
}

void AshValleyGame::SetVisualQuality(VisualQuality quality) {
    quality_=quality;
    lighting_=EnvironmentLighting(lightingPreset_,quality_);
    lighting_.timeSeconds=static_cast<float>(visualTime_);
}
void AshValleyGame::SetLightingPreset(LightingPreset lighting) {
    lightingPreset_=lighting;
    lighting_=EnvironmentLighting(lightingPreset_,quality_);
    lighting_.timeSeconds=static_cast<float>(visualTime_);
}
void AshValleyGame::AddEnvironmentLod(std::array<MeshHandle,3> meshes,std::array<MaterialHandle,3> materials,
    DirectX::XMFLOAT3 position,DirectX::XMFLOAT3 scale,float yaw,unsigned layer,float density,float sourceHeight) {
    Transform transform;
    transform.position=position;
    transform.scale=scale;
    transform.rotation=RotationAroundY(yaw);
    LodInstance instance;
    instance.meshes=std::move(meshes);
    instance.materials=std::move(materials);
    DirectX::XMStoreFloat4x4(&instance.world,LocalMatrix(transform));
    instance.center={position.x,position.y+scale.y*sourceHeight*.5f,position.z};
    instance.layer=layer;
    instance.density=density;
    environment_.push_back(std::move(instance));
}

} // namespace hollow::game
