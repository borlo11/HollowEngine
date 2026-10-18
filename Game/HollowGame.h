#pragma once

#include "Engine/Core/Input.h"
#include "Engine/Renderer/FrameMatrices.h"
#include "Engine/Renderer/Lighting.h"
#include "Engine/Renderer/Mesh.h"
#include "Engine/Renderer/RenderItem.h"
#include "Engine/World/Camera.h"

#include <array>
#include <cstdint>
#include <span>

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
    void UpdateItems();

    Logger& logger_;
    D3D11Renderer& renderer_;
    Input& input_;
    Camera camera_;
    MeshHandle groundMesh_;
    MeshHandle cubeMesh_;
    std::array<RenderItem, 4> items_{};
    FrameMatrices frame_{};
    FrameLighting lighting_{};
    double rotationRadians_ = 0.35;
    double sampleSeconds_ = 0.0;
    std::uint64_t sampleFrames_ = 0;
};

} // namespace hollow::game
