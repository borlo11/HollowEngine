#include "Game/VisualSettings.h"
#include <cmath>

namespace hollow::game {

EnvironmentQuality QualitySettings(VisualQuality quality) noexcept {
    switch (quality) {
    case VisualQuality::Low: return {24,85,500,28,.42f,.62f,1024,42,650};
    case VisualQuality::Medium: return {34,120,700,45,.70f,.82f,2048,60,850};
    default: return {45,155,1000,65,1,1,2048,78,1100};
    }
}
std::string_view QualityName(VisualQuality quality) noexcept {
    switch (quality) { case VisualQuality::Low:return "Low"; case VisualQuality::Medium:return "Medium";default:return "High"; }
}
std::string_view LightingName(LightingPreset preset) noexcept {
    return preset==LightingPreset::Daylight?"Daylight":"Golden hour";
}
FrameLighting EnvironmentLighting(LightingPreset preset,VisualQuality quality) noexcept {
    const auto settings=QualitySettings(quality);
    FrameLighting light;
    light.directionalLightCount=1;
    light.shadow.enabled=true;
    light.shadow.maxDistance=settings.shadowDistance;
    light.shadow.resolution=settings.shadowResolution;
    light.shadow.depthBias=.035f;
    light.sky.enabled=true;
    light.hemisphere.enabled=true;
    if (preset==LightingPreset::GoldenHour) {
        light.directionalLights[0]={{-.72f,-.29f,.47f},{1.0f,.85f,.65f},1.55f};
        light.hemisphere.skyColor={.57f,.67f,.82f};
        light.hemisphere.groundColor={.29f,.32f,.27f};
        light.hemisphere.intensity=.90f;
        light.sky.horizonColor={.88f,.77f,.63f};
        light.sky.zenithColor={.34f,.48f,.65f};
        light.sky.sunColor={1.0f,.87f,.65f};
        light.sky.sunSizeDegrees=.72f;
        light.fog={true,{.76f,.72f,.67f},125,settings.farPlane*.88f};
    } else {
        light.directionalLights[0]={{.44f,-.78f,.38f},{1.0f,.96f,.88f},1.08f};
        light.hemisphere.skyColor={.66f,.74f,.83f};
        light.hemisphere.groundColor={.32f,.34f,.28f};
        light.hemisphere.intensity=.83f;
        light.sky.horizonColor={.76f,.81f,.82f};
        light.sky.zenithColor={.36f,.53f,.71f};
        light.sky.sunColor={1,.95f,.83f};
        light.fog={true,{.72f,.78f,.80f},140,settings.farPlane*.90f};
    }
    return light;
}
unsigned SelectEnvironmentLod(float distance,float nearDistance,float midDistance,unsigned previous) noexcept {
    if (!std::isfinite(distance) || distance<0 || !(nearDistance>0) || !(midDistance>nearDistance)) return 2;
    if (previous==0 && distance<nearDistance*1.08f) return 0;
    if (previous==1 && distance>nearDistance*.92f && distance<midDistance*1.08f) return 1;
    if (previous==2 && distance>midDistance*.92f) return 2;
    return distance<nearDistance?0u:distance<midDistance?1u:2u;
}

} // namespace hollow::game
