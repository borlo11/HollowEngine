#include "Game/HollowGame.h"
#include "Game/CubeGeometry.h"
#include "Game/SceneGeometry.h"

#include "Engine/Assets/AssetManager.h"
#include "Engine/Core/Logger.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <SDL3/SDL_scancode.h>

#include <cmath>
#include <iomanip>
#include <numbers>
#include <sstream>
#include <utility>

namespace hollow::game {

namespace {

constexpr const char* ObeliskPath = "Models/hollow_obelisk.obj";

// The spinning cube sits here and only turns around the vertical axis.
constexpr DirectX::XMFLOAT3 SpinningCubePosition{-3.0f, 0.75f, 3.0f};

// Adding an object to the world is this one call. The inputs below are constants of the demo, so a
// failure is a programming error: Value() throws with the scene's description of the problem and
// the constructor (and with it the start-up) fails loudly instead of running without an object.
EntityId Spawn(Scene& scene, MeshHandle mesh, MaterialHandle material, DirectX::XMFLOAT3 position) {
    EntityDesc description;
    description.transform.position = position;
    description.mesh = std::move(mesh);
    description.material = std::move(material);
    return scene.Create(description).Value();
}

} // namespace

HollowGame::HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input, AssetManager& assets)
    : logger_(logger), renderer_(renderer), input_(input), scene_(32), physics_(scene_) {
    auto groundVertices = renderer_.CreateVertexBuffer(GroundVertices);
    auto groundIndices = renderer_.CreateIndexBuffer(GroundIndices);
    const MeshHandle groundMesh = renderer_.CreateMesh(std::move(groundVertices), std::move(groundIndices));

    auto cubeVertices = renderer_.CreateVertexBuffer(CubeVertices);
    auto cubeIndices = renderer_.CreateIndexBuffer(CubeIndices);
    const MeshHandle cubeMesh = renderer_.CreateMesh(std::move(cubeVertices), std::move(cubeIndices));

    // Both textures are shared: every cube uses one crate material, and a missing file is
    // reported once and replaced by the visible "missing texture" checker.
    const TextureHandle groundTexture = assets.LoadTextureOrFallback("Textures/hollow_ground.png");
    const TextureHandle crateTexture = assets.LoadTextureOrFallback("Textures/hollow_crate.png");

    // The obelisk replaces the tall scaled cube of the earlier demo: an original model imported
    // from an OBJ file at startup. A file that cannot be loaded is reported once in the log and
    // replaced by the visible fallback box, so the scene never silently loses an object. The
    // options give its stone a faint highlight (an MTL file cannot carry one in this engine).
    obelisk_ = assets.LoadModelOrFallback(ObeliskPath, ModelOptions{SpecularParams{0.15f, 16.0f}, {}});

    // Three procedural materials: a nearly matte ground, a polished crate (the middle cube shows a
    // clear Blinn-Phong highlight) and a dull crate shared by the spinning cube.
    const MaterialHandle groundMaterial = renderer_.CreateMaterial({0.85f, 0.95f, 0.85f, 1.0f},
        groundTexture, TextureSampling{}, SpecularParams{0.06f, 12.0f});
    const MaterialHandle polishedCrate = renderer_.CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.7f, 64.0f});
    const MaterialHandle dullCrate = renderer_.CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.12f, 8.0f});
    // The ghost platform has the same shape as the solid one but a reddish tint, and the falling
    // bodies are bluish, so that the three kinds of object can be told apart on screen.
    const MaterialHandle ghostCrate = renderer_.CreateMaterial({1.0f, 0.62f, 0.62f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.12f, 8.0f});
    const MaterialHandle bodyCrate = renderer_.CreateMaterial({0.65f, 0.82f, 1.0f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.45f, 40.0f});

    // The world: the meshes and materials above are shared handles, every entity keeps its own
    // transform. The layout of everything that takes part in physics (ground, crate, platforms,
    // falling and sliding bodies) is the table demo::kParts, which the physics tests also use; each
    // entry becomes one entity with the collider or body it asks for. The ghost platform has none.
    // The model's origin is the centre of its base, so it stands on the ground at y = 0;
    // CreateModel makes one entity per model part under a common root that places the whole model.
    // The spinning cube and the obelisk are visual only (no collider).
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        const demo::Part& part = demo::kParts[i];
        MeshHandle mesh = cubeMesh;
        MaterialHandle material;
        switch (part.visual) {
        case demo::Visual::Ground: mesh = groundMesh; material = groundMaterial; break;
        case demo::Visual::Crate: material = polishedCrate; break;
        case demo::Visual::SolidPlatform: material = dullCrate; break;
        case demo::Visual::GhostPlatform: material = ghostCrate; break;
        case demo::Visual::Body: material = bodyCrate; break;
        }
        demoEntities_[i] = demo::SpawnPart(scene_, physics_, part, std::move(mesh), std::move(material)).Value();
    }
    spinningCube_ = Spawn(scene_, cubeMesh, dullCrate, SpinningCubePosition);
    Transform obeliskPlacement;
    obeliskPlacement.position = {3.0f, 0.0f, 5.0f};
    obeliskPlacement.rotation = RotationAroundY(-0.5f);
    static_cast<void>(scene_.CreateModel(*obelisk_, obeliskPlacement).Value());

    // Cool ambient sky light, a warm sun from the upper left behind the camera (it travels toward
    // +X, -Y and +Z) and a weak cool fill from the right.
    lighting_.ambientColor = {0.62f, 0.70f, 0.85f};
    lighting_.ambientIntensity = 0.30f;
    lighting_.directionalLights[0] = DirectionalLight{{0.45f, -0.80f, 0.40f}, {1.00f, 0.95f, 0.85f}, 1.00f};
    lighting_.directionalLights[1] = DirectionalLight{{-0.60f, -0.30f, -0.70f}, {0.55f, 0.65f, 0.85f}, 0.30f};
    lighting_.directionalLightCount = 2;
    // The sun (light 0) casts shadows within 40 units of the camera: the crates, the platforms and the
    // falling bodies darken the ground and each other; the cool fill light and the ambient term stay unshadowed.
    lighting_.shadow.enabled = true;
    lighting_.shadow.maxDistance = 40.0f;
    UpdateFrame();
}

const FrameMatrices& HollowGame::Frame() const noexcept {
    return frame_;
}

const FrameLighting& HollowGame::Lighting() const noexcept {
    return lighting_;
}

void HollowGame::UpdateFrame() {
    using namespace DirectX;
    XMStoreFloat4x4(&frame_.view, camera_.View());
    XMStoreFloat4x4(&frame_.projection, XMMatrixPerspectiveFovLH(
        XM_PI / 3.0f, renderer_.AspectRatio(), 0.1f, 100.0f));
}

void HollowGame::ReportSceneError(const Result<void>& result) {
    // A rejected scene update leaves the previous state in place; say so once, not every frame.
    if (!result && !sceneErrorReported_) {
        sceneErrorReported_ = true;
        logger_.Error("Scene update rejected: " + result.GetError().Describe());
    }
}

void HollowGame::RestartDemoBodies() {
    for (std::size_t i = 0; i < demo::kParts.size(); ++i) {
        if (demo::kParts[i].role == demo::Role::Dynamic) {
            const auto restarted = demo::RestartBody(physics_, demoEntities_[i], demo::kParts[i]);
            if (!restarted && !physicsErrorReported_) {
                physicsErrorReported_ = true;
                logger_.Error("Could not restart a demo body: " + restarted.GetError().Describe());
            }
        }
    }
}

void HollowGame::AdvancePhysics(double deltaSeconds) {
    // The real frame time goes in unchanged: the physics system turns it into whole fixed steps and
    // reports the time it had to drop after a stall (it never loops longer than its step limit).
    const auto advanced = physics_.Advance(deltaSeconds);
    if (!advanced) {
        if (!physicsErrorReported_) {
            physicsErrorReported_ = true;
            logger_.Error("Physics update rejected: " + advanced.GetError().Describe());
        }
        return;
    }
    discardedSinceLog_ += advanced.Value().discardedSeconds;

    restartTimer_ += deltaSeconds;
    if (restartTimer_ >= demo::kRestartSeconds) {
        restartTimer_ = std::fmod(restartTimer_, demo::kRestartSeconds);
        RestartDemoBodies();
    }
}

FrameView HollowGame::PrepareFrame() {
    renderQueue_.Collect(scene_.BuildRenderItems());
    return FrameView{renderQueue_.Items(), &frame_, &lighting_};
}

void HollowGame::Update(double deltaSeconds) {
    const float forward = (input_.IsKeyDown(SDL_SCANCODE_W) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_S) ? 1.0f : 0.0f);
    const float right = (input_.IsKeyDown(SDL_SCANCODE_D) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_A) ? 1.0f : 0.0f);
    const float vertical = (input_.IsKeyDown(SDL_SCANCODE_SPACE) ? 1.0f : 0.0f)
        - (input_.IsKeyDown(SDL_SCANCODE_LCTRL) ? 1.0f : 0.0f);
    camera_.Look(input_.MouseDeltaX(), input_.MouseDeltaY());
    camera_.Move(forward, right, vertical, static_cast<float>(deltaSeconds));
    rotationRadians_ = std::remainder(rotationRadians_ + deltaSeconds * 0.7,
        2.0 * std::numbers::pi);

    Transform spin;
    spin.position = SpinningCubePosition;
    spin.rotation = RotationAroundY(static_cast<float>(rotationRadians_));
    ReportSceneError(scene_.SetTransform(spinningCube_, spin));
    // Order of a frame: input and game logic above, then physics (0..N fixed steps that write the
    // positions of the dynamic bodies into the scene), then the camera matrices; PrepareFrame builds the
    // render list from the scene afterwards.
    AdvancePhysics(deltaSeconds);
    UpdateFrame();

    sampleSeconds_ += deltaSeconds;
    ++sampleFrames_;
    if (sampleSeconds_ >= 1.0) {
        std::ostringstream message;
        message << std::fixed << std::setprecision(2)
                << "Game update: " << static_cast<double>(sampleFrames_) / sampleSeconds_
                << " updates/s, delta time " << deltaSeconds * 1000.0 << " ms";
        logger_.Info(message.str());
        if (discardedSinceLog_ > 0.0) {
            std::ostringstream dropped;
            dropped << std::fixed << std::setprecision(3) << "Physics could not keep up: " << discardedSinceLog_
                    << " s of simulated time were dropped in the last second (steps are capped per frame).";
            logger_.Warning(dropped.str());
            discardedSinceLog_ = 0.0;
        }
        sampleSeconds_ = 0.0;
        sampleFrames_ = 0;
    }
}

} // namespace hollow::game
