#include "Game/VisualSettings.h"
#include "Engine/Renderer/LightingMath.h"
#include "TestSupport.h"
#include <cmath>
#include <limits>
using namespace hollow;
using namespace hollow::game;
using namespace hollow::test;

HOLLOW_TEST(EnvironmentQualityScalesWorkWithoutRemovingPlayableTrees) {
    const auto low=QualitySettings(VisualQuality::Low),high=QualitySettings(VisualQuality::High);
    Require(low.forestDistance>200,"all playable tree colliders remain within visual range");
    Require(low.groundCoverFraction<high.groundCoverFraction && low.groundCoverDistance<high.groundCoverDistance,"near clutter cost is scalable");
    Require(low.shadowResolution<high.shadowResolution && low.shadowDistance<high.shadowDistance,"shadow work is scalable");
    Require(high.farPlane>1000,"remote valley remains inside far clipping plane");
}
HOLLOW_TEST(EnvironmentLodHasHysteresisAndSupportsCameraTeleports) {
    RequireEqual(SelectEnvironmentLod(44,45,155),0u,"near level initially");
    RequireEqual(SelectEnvironmentLod(47,45,155,0),0u,"small outward motion cannot flicker");
    RequireEqual(SelectEnvironmentLod(43,45,155,1),1u,"small inward motion keeps middle level");
    RequireEqual(SelectEnvironmentLod(100,45,155,0),1u,"beyond band transitions");
    RequireEqual(SelectEnvironmentLod(500,45,155,0),2u,"teleport picks distant mesh immediately");
    RequireEqual(SelectEnvironmentLod(10,45,155,2),0u,"return teleport restores close mesh");
    RequireEqual(SelectEnvironmentLod(std::numeric_limits<float>::quiet_NaN(),45,155),2u,"bad distance conservatively chooses cheap geometry");
}
HOLLOW_TEST(EnvironmentLightingKeepsGoldenSunAndCoolReadableAmbientSeparate) {
    for (auto quality:{VisualQuality::Low,VisualQuality::Medium,VisualQuality::High}) {
        const auto golden=EnvironmentLighting(LightingPreset::GoldenHour,quality);
        const auto day=EnvironmentLighting(LightingPreset::Daylight,quality);
        Require(golden.hemisphere.enabled && golden.hemisphere.skyColor.z>golden.hemisphere.skyColor.x,"sky fill remains cool");
        Require(golden.directionalLights[0].color.x>golden.directionalLights[0].color.z,"sun alone provides warm cast");
        Require(std::abs(golden.directionalLights[0].direction.y)<std::abs(day.directionalLights[0].direction.y),"golden sunlight is lower");
        Require(golden.fog.endDistance>golden.fog.startDistance+200,"atmospheric layers have depth");
    }
}
int main(int argc,char** argv) { return RunAll("HollowVisualSettingsTests",argc,argv); }
