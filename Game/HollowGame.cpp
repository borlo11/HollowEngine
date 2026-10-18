#include "Game/HollowGame.h"
#include "Game/CubeGeometry.h"
#include "Game/SceneGeometry.h"

#include "Engine/Assets/AssetManager.h"
#include "Engine/Core/Logger.h"
#include "Engine/Renderer/D3D11Renderer.h"

#include <SDL3/SDL_scancode.h>

#include <cmath>
#include <cstddef>
#include <iomanip>
#include <numbers>
#include <sstream>
#include <utility>

namespace hollow::game {

namespace {
// Render list layout (see HollowGame::items_): ground, centre cube, spinning cube, then the
// parts of the obelisk.
constexpr std::size_t SpinningCubeItem = 2;
constexpr std::size_t FirstObeliskItem = 3;

constexpr const char* ObeliskPath = "Models/hollow_obelisk.obj";

DirectX::XMFLOAT4X4 World(DirectX::FXMMATRIX scale, DirectX::FXMMATRIX rotation,
                          DirectX::FXMMATRIX translation) {
    DirectX::XMFLOAT4X4 result{};
    DirectX::XMStoreFloat4x4(&result, scale * rotation * translation);
    return result;
}
}

HollowGame::HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input, AssetManager& assets)
    : logger_(logger), renderer_(renderer), input_(input) {
    using namespace DirectX;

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

    items_.reserve(FirstObeliskItem + obelisk_->Parts().size());
    items_.push_back(RenderItem{groundMesh, World(XMMatrixIdentity(), XMMatrixIdentity(), XMMatrixIdentity()),
        groundMaterial});
    items_.push_back(RenderItem{cubeMesh, World(XMMatrixIdentity(), XMMatrixIdentity(),
        XMMatrixTranslation(0.0f, 0.75f, 0.0f)), polishedCrate});
    items_.push_back(RenderItem{cubeMesh, SpinningCubeWorld(), dullCrate});
    // The model's origin is the centre of its base, so it stands on the ground at y = 0.
    obelisk_->AppendRenderItems(World(XMMatrixIdentity(), XMMatrixRotationY(-0.5f),
        XMMatrixTranslation(3.0f, 0.0f, 5.0f)), items_);

    // Cool ambient sky light, a warm sun from the upper left behind the camera (it travels toward
    // +X, -Y and +Z) and a weak cool fill from the right.
    lighting_.ambientColor = {0.62f, 0.70f, 0.85f};
    lighting_.ambientIntensity = 0.30f;
    lighting_.directionalLights[0] = DirectionalLight{{0.45f, -0.80f, 0.40f}, {1.00f, 0.95f, 0.85f}, 1.00f};
    lighting_.directionalLights[1] = DirectionalLight{{-0.60f, -0.30f, -0.70f}, {0.55f, 0.65f, 0.85f}, 0.30f};
    lighting_.directionalLightCount = 2;
    UpdateFrame();
}

std::span<const RenderItem> HollowGame::RenderItems() const noexcept {
    return items_;
}

const FrameMatrices& HollowGame::Frame() const noexcept {
    return frame_;
}

const FrameLighting& HollowGame::Lighting() const noexcept {
    return lighting_;
}

DirectX::XMFLOAT4X4 HollowGame::SpinningCubeWorld() const {
    using namespace DirectX;
    return World(XMMatrixIdentity(), XMMatrixRotationY(static_cast<float>(rotationRadians_)),
        XMMatrixTranslation(-3.0f, 0.75f, 3.0f));
}

void HollowGame::UpdateFrame() {
    using namespace DirectX;
    XMStoreFloat4x4(&frame_.view, camera_.View());
    XMStoreFloat4x4(&frame_.projection, XMMatrixPerspectiveFovLH(
        XM_PI / 3.0f, renderer_.AspectRatio(), 0.1f, 100.0f));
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
    items_[SpinningCubeItem].world = SpinningCubeWorld();
    UpdateFrame();

    sampleSeconds_ += deltaSeconds;
    ++sampleFrames_;
    if (sampleSeconds_ >= 1.0) {
        std::ostringstream message;
        message << std::fixed << std::setprecision(2)
                << "Game update: " << static_cast<double>(sampleFrames_) / sampleSeconds_
                << " updates/s, delta time " << deltaSeconds * 1000.0 << " ms";
        logger_.Info(message.str());
        sampleSeconds_ = 0.0;
        sampleFrames_ = 0;
    }
}

} // namespace hollow::game
