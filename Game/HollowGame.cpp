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

namespace hollow::game {

namespace {
DirectX::XMFLOAT4X4 World(DirectX::FXMMATRIX scale, DirectX::FXMMATRIX rotation,
                          DirectX::FXMMATRIX translation) {
    DirectX::XMFLOAT4X4 result{};
    DirectX::XMStoreFloat4x4(&result, scale * rotation * translation);
    return result;
}
}

HollowGame::HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input, AssetManager& assets)
    : logger_(logger), renderer_(renderer), input_(input) {
    auto groundVertices = renderer_.CreateVertexBuffer(GroundVertices);
    auto groundIndices = renderer_.CreateIndexBuffer(GroundIndices);
    groundMesh_ = renderer_.CreateMesh(std::move(groundVertices), std::move(groundIndices));

    auto cubeVertices = renderer_.CreateVertexBuffer(CubeVertices);
    auto cubeIndices = renderer_.CreateIndexBuffer(CubeIndices);
    cubeMesh_ = renderer_.CreateMesh(std::move(cubeVertices), std::move(cubeIndices));

    // Both textures are shared: every cube uses one crate material, and a missing file is
    // reported once and replaced by the visible "missing texture" checker.
    const TextureHandle groundTexture = assets.LoadTextureOrFallback("Textures/hollow_ground.png");
    const TextureHandle crateTexture = assets.LoadTextureOrFallback("Textures/hollow_crate.png");

    // Three materials: a nearly matte ground, a polished crate (the middle cube shows a clear
    // Blinn-Phong highlight) and a dull crate shared by the other two cubes.
    items_[0].mesh = groundMesh_;
    items_[0].material = renderer_.CreateMaterial({0.85f, 0.95f, 0.85f, 1.0f}, groundTexture,
        TextureSampling{}, SpecularParams{0.06f, 12.0f});
    const MaterialHandle polishedCrate = renderer_.CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.7f, 64.0f});
    const MaterialHandle dullCrate = renderer_.CreateMaterial({1.0f, 1.0f, 1.0f, 1.0f},
        crateTexture, TextureSampling{}, SpecularParams{0.12f, 8.0f});
    items_[1].mesh = cubeMesh_;
    items_[1].material = polishedCrate;
    items_[2].mesh = cubeMesh_;
    items_[2].material = dullCrate;
    items_[3].mesh = cubeMesh_;
    items_[3].material = dullCrate;

    // Cool ambient sky light, a warm sun from the upper left behind the camera (it travels toward
    // +X, -Y and +Z) and a weak cool fill from the right.
    lighting_.ambientColor = {0.62f, 0.70f, 0.85f};
    lighting_.ambientIntensity = 0.30f;
    lighting_.directionalLights[0] = DirectionalLight{{0.45f, -0.80f, 0.40f}, {1.00f, 0.95f, 0.85f}, 1.00f};
    lighting_.directionalLights[1] = DirectionalLight{{-0.60f, -0.30f, -0.70f}, {0.55f, 0.65f, 0.85f}, 0.30f};
    lighting_.directionalLightCount = 2;
    UpdateItems();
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

void HollowGame::UpdateItems() {
    using namespace DirectX;
    items_[0].world = XMFLOAT4X4{
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    items_[1].world = World(XMMatrixIdentity(), XMMatrixIdentity(),
        XMMatrixTranslation(0.0f, 0.75f, 0.0f));
    items_[2].world = World(XMMatrixIdentity(), XMMatrixRotationY(static_cast<float>(rotationRadians_)),
        XMMatrixTranslation(-3.0f, 0.75f, 3.0f));
    items_[3].world = World(XMMatrixScaling(0.75f, 1.5f, 0.75f),
        XMMatrixRotationY(-0.5f), XMMatrixTranslation(3.0f, 1.125f, 5.0f));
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
    UpdateItems();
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
