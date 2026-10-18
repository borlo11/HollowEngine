#pragma once

#include "Engine/Core/Input.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/Model.h"
#include "Engine/Renderer/RenderItem.h"
#include "Engine/World/Camera.h"

#include <cstdint>
#include <span>
#include <vector>

namespace hollow {
class AssetManager;
class Logger;
class D3D11Renderer;
}

namespace hollow::game {

class HollowGame final {
public:
    HollowGame(Logger& logger, D3D11Renderer& renderer, Input& input, AssetManager& assets);
    HollowGame(const HollowGame&) = delete;
    HollowGame& operator=(const HollowGame&) = delete;
    HollowGame(HollowGame&&) = delete;
    HollowGame& operator=(HollowGame&&) = delete;

    void Update(double deltaSeconds);
    [[nodiscard]] std::span<const RenderItem> RenderItems() const noexcept;
    [[nodiscard]] const FrameMatrices& Frame() const noexcept;
    [[nodiscard]] const FrameLighting& Lighting() const noexcept;

private:
    void UpdateFrame();
    [[nodiscard]] DirectX::XMFLOAT4X4 SpinningCubeWorld() const;

    Logger& logger_;
    D3D11Renderer& renderer_;
    Input& input_;
    Camera camera_;
    // The imported obelisk is kept as a model (not just as its render items) so its meshes,
    // materials and texture stay alive for as long as the game does.
    ModelHandle obelisk_;
    // Built once in the constructor: the ground, two procedural cubes, then one item per part of
    // the obelisk. Update() only rewrites the world matrix of the spinning cube, so the vector
    // never reallocates and nothing is created per frame.
    std::vector<RenderItem> items_;
    FrameMatrices frame_{};
    FrameLighting lighting_{};
    double rotationRadians_ = 0.35;
    double sampleSeconds_ = 0.0;
    std::uint64_t sampleFrames_ = 0;
};

} // namespace hollow::game
