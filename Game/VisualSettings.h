#pragma once

#include "Engine/Renderer/Lighting.h"
#include <array>
#include <cstdint>
#include <string_view>

namespace hollow::game {

enum class VisualQuality { Low, Medium, High };
enum class LightingPreset { Daylight, GoldenHour };
struct EnvironmentQuality {
    float nearTreeDistance, midTreeDistance, forestDistance, groundCoverDistance;
    float groundCoverFraction, remoteForestFraction;
    std::uint32_t shadowResolution;
    float shadowDistance, farPlane;
};
[[nodiscard]] EnvironmentQuality QualitySettings(VisualQuality quality) noexcept;
[[nodiscard]] std::string_view QualityName(VisualQuality quality) noexcept;
[[nodiscard]] std::string_view LightingName(LightingPreset preset) noexcept;
[[nodiscard]] FrameLighting EnvironmentLighting(LightingPreset preset,VisualQuality quality) noexcept;
// Hysteresis keeps a tree at its current level inside a narrow transition band.
[[nodiscard]] unsigned SelectEnvironmentLod(float distance,float nearDistance,float midDistance,
    unsigned previous=3) noexcept;

} // namespace hollow::game
