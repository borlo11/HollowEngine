#pragma once

#include "Game/ArchitectureGeometry.h"
#include "Game/TownPlan.h"

#include <cstddef>

namespace hollow::game::town {

struct ArchitectureMapping {
    architecture::Profile profile;
    unsigned variation;
};

// The single authored mapping from a town-plan site to its architectural
// vocabulary. ordinal is the global Buildings() ordinal, not a house ordinal.
[[nodiscard]] inline ArchitectureMapping MapArchitecture(const BuildingSite& site,
    std::size_t ordinal) noexcept {
    architecture::Profile profile;
    if (site.kind == BuildingKind::House) {
        profile = site.position.z < -7.0f ? architecture::Profile::PorchHouse
            : (site.position.x < -13.0f ? architecture::Profile::RanchHouse
                : architecture::Profile::CraftsmanHouse);
    } else if (site.kind == BuildingKind::Diner) profile = architecture::Profile::Diner;
    else if (site.kind == BuildingKind::Garage) profile = architecture::Profile::Garage;
    else if (site.kind == BuildingKind::Civic)
        profile = ordinal == 26 ? architecture::Profile::CommunityHall : architecture::Profile::Municipal;
    else profile = architecture::Profile::Retail;

    // Main Street's three authored commercial fronts use reserved variation
    // bands.  This keeps the public geometry API small while making the real
    // plan sites stable (ordinal changes elsewhere cannot swap their facades).
    const unsigned variation = site.name == "Ash Valley General Store" ? 1000u
        : site.name == "Ash Valley Post Office" ? 1002u
        : site.kind == BuildingKind::House
        ? (site.position.z < -7.0f ? 0u : (site.position.x < -13.0f ? 1u : 2u)) * 8u
            + static_cast<unsigned>((ordinal + site.palette) % 8u)
        : static_cast<unsigned>(ordinal);
    return {profile, variation};
}

} // namespace hollow::game::town
