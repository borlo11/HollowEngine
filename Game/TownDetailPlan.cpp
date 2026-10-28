#include "Game/TownDetailPlan.h"
#include "Game/TownPlan.h"

#include <cmath>

namespace hollow::game::town_detail {
namespace {
constexpr float pi=3.14159265359f;
constexpr std::array<SignSite,8> signs{{
    {"stop",{-38,0,-9.8f},pi,.75f,.75f,2.25f,true},
    {"stop",{30,0,-9.8f},pi,.75f,.75f,2.25f,true},
    {"speed_limit_25",{-53,0,-19},pi*.5f,.5f,.625f,2.3f,false},
    {"speed_limit_25",{53,0,-9.3f},-pi*.5f,.5f,.625f,2.3f,false},
    {"riverbend",{-39,0,22.5f},0,1.5f,.375f,2.35f,false},
    {"cedar_lane",{39,0,22.5f},0,1.5f,.375f,2.35f,false},
    {"main_street",{-31,0,-18.8f},0,1.5f,.375f,2.35f,false},
    {"riverwalk",{-8.5f,0,-9.2f},0,1.2f,.8f,2.4f,false},
}};
// Repairs follow the actual carriageways: a service trench, corner patch and
// several worn utility excavations. They never extend into water or gardens.
constexpr std::array<RepairSite,6> repairs{{
    {{-42,0,-15.3f},7,1.4f,0,0x415601u},
    {{-34,0,-14},1.1f,5.8f,0,0x415602u},
    {{26,0,-11.8f},4,1.1f,0,0x415603u},
    {{34,0,41},4,2.5f,0,0x415604u},
    {{-13,0,56},5,1.6f,0,0x415605u},
    {{34,0,91},2,4,0,0x415606u},
}};
constexpr std::array<AnnexSite,5> annexes{{{6,0},{12,1},{17,2},{20,0},{24,1}}};
// House 20 deliberately has no fence: its left flank is beside the sidewalk
// of the Z=56 cross street. The nearby house 21 has room for a garden boundary.
constexpr std::array<std::size_t,5> fencedHouses{6,12,17,21,24};
}

std::span<const SignSite> Signs() noexcept { return signs; }
std::span<const RepairSite> Repairs() noexcept { return repairs; }
std::span<const AnnexSite> Annexes() noexcept { return annexes; }
std::span<const FenceSite> Fences() noexcept {
    static const auto fences=[] {
        std::array<FenceSite,5> result{};
        const auto buildings=town::Buildings();
        for (std::size_t index=0;index<result.size();++index) {
            const auto& house=buildings[fencedHouses[index]];
            const float x=-house.size.x*.5f-1.7f,z=1;
            const float sine=std::sin(house.yaw),cosine=std::cos(house.yaw);
            result[index]={{house.position.x+cosine*x+sine*z,house.position.y,
                house.position.z-sine*x+cosine*z},house.size.z-1,house.yaw+pi*.5f};
        }
        return result;
    }();
    return fences;
}

bool CanReadTownMap(const std::array<float,3>& position) noexcept {
    for (float value:position) if (!std::isfinite(value)) return false;
    if (position[2]>=kTownMapPosition.z-.1f) return false;
    const float dx=position[0]-kTownMapPosition.x;
    const float dy=position[1]-(kTownMapPosition.y+.9f);
    const float dz=position[2]-kTownMapPosition.z;
    return dx*dx+dy*dy+dz*dz<=2.8f*2.8f;
}

} // namespace hollow::game::town_detail
