#pragma once

#include <DirectXMath.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace hollow::game::town_detail {

// Authored placements, metres in the same world space as TownPlan. Sign meshes
// face local -Z; texture names are basenames, without extension or directory.
struct SignSite {
    const char* texture;
    DirectX::XMFLOAT3 position;
    float yaw, width, height, centreHeight;
    bool octagon;
};
struct RepairSite {
    DirectX::XMFLOAT3 position;
    float width, depth, yaw;
    std::uint32_t seed;
};
// Fence mesh length is along local X, as for RuralGeometry::MakeFenceSegment.
struct FenceSite {
    DirectX::XMFLOAT3 position;
    float length, yaw;
};
struct AnnexSite { std::size_t buildingIndex; unsigned variant; };

[[nodiscard]] std::span<const SignSite> Signs() noexcept;
[[nodiscard]] std::span<const RepairSite> Repairs() noexcept;
[[nodiscard]] std::span<const FenceSite> Fences() noexcept;
[[nodiscard]] std::span<const AnnexSite> Annexes() noexcept;

inline constexpr DirectX::XMFLOAT3 kTownMapPosition{-5.2f,0,-9};

// The existing board faces -Z. Only read it from the public front side, within
// 2.8m of its ground-level interaction centre. Input is the player's body centre
// (normally Y=.9), not the elevated camera. Nonfinite poses never activate it.
[[nodiscard]] bool CanReadTownMap(const std::array<float,3>& playerPosition) noexcept;

} // namespace hollow::game::town_detail
