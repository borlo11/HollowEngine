#pragma once

#include <DirectXMath.h>

#include <array>
#include <span>
#include <string_view>

namespace hollow::game::town {

struct AreaBounds { float minX, maxX, minZ, maxZ; };
inline constexpr AreaBounds kPlayableArea{-60, 60, -38, 118};
inline constexpr float kPlayerBoundaryInset = .4f;

enum class BuildingKind { Store, Diner, Garage, House, Civic };
struct BuildingSite {
    std::string_view name;
    BuildingKind kind;
    DirectX::XMFLOAT3 position; // floor at Y=0
    DirectX::XMFLOAT3 size;
    float yaw;
    unsigned palette;
};
struct RoadSegment {
    DirectX::XMFLOAT3 from;
    DirectX::XMFLOAT3 to;
    float width;
};

[[nodiscard]] std::span<const BuildingSite> Buildings() noexcept;
[[nodiscard]] std::span<const RoadSegment> Roads() noexcept;
[[nodiscard]] RoadSegment EntrancePath(const BuildingSite& site) noexcept;
[[nodiscard]] bool IsBuildingFootprint(float x, float z, float padding = 0) noexcept;
[[nodiscard]] bool IsStreet(float x, float z, float shoulder = 0) noexcept;
[[nodiscard]] bool IsSceneryReserved(float x, float z) noexcept;
[[nodiscard]] bool IsPlayablePose(const std::array<float, 3>& position) noexcept;
[[nodiscard]] std::string_view DistrictName(float x, float z) noexcept;

} // namespace hollow::game::town
