#include "Game/TownPlan.h"

#include <algorithm>
#include <cmath>

namespace hollow::game::town {
namespace {
constexpr float kPi = 3.14159265359f;
constexpr std::array<BuildingSite, 27> kBuildings{{
    {"Ash Valley General Store", BuildingKind::Store, {-44,0,-2.5f}, {12,4.2f,9}, 0, 0},
    {"Hollow Creek Diner", BuildingKind::Diner, {-26,0,-2.5f}, {10,4.0f,9}, 0, 1},
    {"Ash Valley Post Office", BuildingKind::Store, {-15,0,-2.5f}, {10,4.2f,9}, 0, 2},
    {"Route 19 Auto Service", BuildingKind::Garage, {25,0,-1.5f}, {12,4.2f,10}, 0, 3},
    {"Route 19 Fuel and Supply", BuildingKind::Store, {43,0,-2}, {12,4.0f,9}, 0, 0},
    {"Volunteer Fire Station", BuildingKind::Garage, {-44,0,-26}, {12,4.8f,10}, kPi, 4},
    {"Maple Street House 1", BuildingKind::House, {-29,0,-27}, {10,3.4f,9}, kPi, 1},
    {"Maple Street House 2", BuildingKind::House, {-14,0,-27}, {9,3.2f,9}, kPi, 2},
    {"Ash Valley Municipal Office", BuildingKind::Civic, {1,0,-27}, {13,4.8f,10}, kPi, 0},
    {"Maple Street House 3", BuildingKind::House, {18,0,-27}, {10,3.6f,9}, kPi, 3},
    {"Main Street Laundromat", BuildingKind::Store, {34,0,-27}, {10,3.8f,9}, kPi, 2},
    {"Main Street Workshop", BuildingKind::Garage, {49,0,-27}, {10,4.2f,10}, kPi, 3},
    {"Riverbend House 1", BuildingKind::House, {-48,0,31}, {9,3.4f,9}, -kPi/2, 0},
    {"Riverbend House 2", BuildingKind::House, {-48,0,47}, {10,3.2f,9}, -kPi/2, 3},
    {"Riverbend House 3", BuildingKind::House, {-48,0,73}, {9,3.8f,10}, -kPi/2, 2},
    {"Riverbend House 4", BuildingKind::House, {-48,0,101}, {10,3.4f,9}, -kPi/2, 1},
    {"Riverbend House 5", BuildingKind::House, {-20,0,35}, {9,3.2f,9}, kPi/2, 2},
    {"Riverbend House 6", BuildingKind::House, {-20,0,73}, {9,3.6f,9}, kPi/2, 1},
    {"Riverbend House 7", BuildingKind::House, {-20,0,102}, {10,3.5f,9}, kPi/2, 0},
    {"Cedar Lane House 1", BuildingKind::House, {48,0,31}, {10,3.6f,9}, kPi/2, 1},
    {"Cedar Lane House 2", BuildingKind::House, {48,0,47}, {9,3.4f,9}, kPi/2, 2},
    {"Cedar Lane House 3", BuildingKind::House, {48,0,73}, {10,3.2f,9}, kPi/2, 0},
    {"Cedar Lane House 4", BuildingKind::House, {48,0,101}, {9,3.5f,10}, kPi/2, 3},
    {"Cedar Lane House 5", BuildingKind::House, {20,0,35}, {9,3.2f,9}, -kPi/2, 3},
    {"Cedar Lane House 6", BuildingKind::House, {20,0,75}, {9,3.5f,9}, -kPi/2, 1},
    {"Cedar Lane House 7", BuildingKind::House, {20,0,102}, {10,3.6f,9}, -kPi/2, 2},
    {"Ash Valley Community Hall", BuildingKind::Civic, {0,0,103}, {14,5.0f,11}, 0, 2},
}};
constexpr std::array<RoadSegment, 5> kRoads{{
    {{-56,0,-14},{56,0,-14},7.0f},
    {{-34,0,-14},{-34,0,109},5.5f},
    {{34,0,-14},{34,0,109},5.5f},
    {{-54,0,56},{54,0,56},4.8f},
    {{-54,0,91},{54,0,91},5.0f},
}};
}

std::span<const BuildingSite> Buildings() noexcept { return kBuildings; }
std::span<const RoadSegment> Roads() noexcept { return kRoads; }

RoadSegment EntrancePath(const BuildingSite& site) noexcept {
    const float localX = site.kind == BuildingKind::House ? -.2f * site.size.x : 0;
    const float localZ = -.5f * site.size.z - .05f;
    const float sine = std::sin(site.yaw), cosine = std::cos(site.yaw);
    const DirectX::XMFLOAT3 door{site.position.x + cosine*localX + sine*localZ, 0,
        site.position.z - sine*localX + cosine*localZ};
    float closest = 1.0e10f;
    DirectX::XMFLOAT3 end = door;
    for (const auto& road : kRoads) {
        const float dx=road.to.x-road.from.x, dz=road.to.z-road.from.z;
        const float t=std::clamp(((door.x-road.from.x)*dx+(door.z-road.from.z)*dz)/(dx*dx+dz*dz),0.0f,1.0f);
        const float cx=road.from.x+t*dx, cz=road.from.z+t*dz;
        const float ox=door.x-cx, oz=door.z-cz;
        const float distance=std::hypot(ox,oz);
        if (distance<closest && distance>road.width*.5f) {
            closest=distance;
            const float margin=road.width*.5f+.9f;
            end={cx+ox/distance*margin,0,cz+oz/distance*margin};
        }
    }
    return {door,end,1.15f};
}

bool IsBuildingFootprint(float x, float z, float padding) noexcept {
    for (const auto& site : kBuildings) {
        const float dx = x - site.position.x, dz = z - site.position.z;
        const float sine = std::sin(site.yaw), cosine = std::cos(site.yaw);
        const float localX = cosine * dx - sine * dz;
        const float localZ = sine * dx + cosine * dz;
        if (std::abs(localX) <= site.size.x * .5f + padding
                && std::abs(localZ) <= site.size.z * .5f + padding) return true;
    }
    return false;
}

bool IsStreet(float x, float z, float shoulder) noexcept {
    for (const auto& road : kRoads) {
        const float dx = road.to.x - road.from.x, dz = road.to.z - road.from.z;
        const float lengthSquared = dx * dx + dz * dz;
        const float t = std::clamp(((x - road.from.x) * dx + (z - road.from.z) * dz) / lengthSquared, 0.0f, 1.0f);
        const float offsetX = x - (road.from.x + t * dx), offsetZ = z - (road.from.z + t * dz);
        const float radius = road.width * .5f + shoulder;
        if (offsetX * offsetX + offsetZ * offsetZ <= radius * radius) return true;
    }
    return false;
}

bool IsSceneryReserved(float x, float z) noexcept {
    const bool nearRectangle = x>kPlayableArea.minX-2 && x<kPlayableArea.maxX+2
        && z>kPlayableArea.minZ-2 && z<kPlayableArea.maxZ+2;
    if (nearRectangle && (std::abs(x-kPlayableArea.minX)<2 || std::abs(x-kPlayableArea.maxX)<2
            || std::abs(z-kPlayableArea.minZ)<2 || std::abs(z-kPlayableArea.maxZ)<2)) return true;
    for (const auto& building : kBuildings) {
        const auto path=EntrancePath(building);
        const float dx=path.to.x-path.from.x,dz=path.to.z-path.from.z;
        const float length=dx*dx+dz*dz;
        if (length<.01f) continue;
        const float t=std::clamp(((x-path.from.x)*dx+(z-path.from.z)*dz)/length,0.0f,1.0f);
        const float ox=x-path.from.x-t*dx,oz=z-path.from.z-t*dz;
        if (ox*ox+oz*oz<1.4f*1.4f) return true;
    }
    return IsBuildingFootprint(x, z, 2.7f) || IsStreet(x, z, 2.2f)
        || (std::abs(x) < 3.5f && z > -15 && z < 76)
        || (x > 2 && x < 11 && z > -6 && z < 8)
        || (x > -12 && x < -2.5f && z > 26 && z < 40)
        || (x > 3 && x < 9 && z > 60 && z < 70)
        || (x > 3.5f && x < 8.5f && z > 39 && z < 58);
}

bool IsPlayablePose(const std::array<float, 3>& p) noexcept {
    for (float value : p) if (!std::isfinite(value)) return false;
    constexpr float inset = kPlayerBoundaryInset - .01f;
    return p[0] >= kPlayableArea.minX + inset && p[0] <= kPlayableArea.maxX - inset
        && p[2] >= kPlayableArea.minZ + inset && p[2] <= kPlayableArea.maxZ - inset
        && p[1] >= -.10f && p[1] <= 30;
}

std::string_view DistrictName(float x, float z) noexcept {
    if (z < -7) return "Ash Valley - Main Street";
    if (x < -13 && z > 22) return "Riverbend neighborhood";
    if (x > 13 && z > 22) return "Cedar Lane neighborhood";
    if (z > 88) return "Community Hall and north green";
    return {};
}

} // namespace hollow::game::town
