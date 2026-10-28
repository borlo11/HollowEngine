#pragma once

#include "Engine/Physics/Aabb.h"
#include "Engine/Physics/CollisionFilter.h"

#include <cstdint>
#include <span>
#include <vector>

namespace hollow {

// The broad phase: which pairs of boxes are worth running the narrow phase on.
//
// A pair is a body `a` and either a later body `b > a` or a static box `b` (bIsStatic). Pairs are
// reported in a canonical order - by a, then body partners in ascending b, then static partners in
// ascending b - so that everything downstream (contact order, solver order) is deterministic and does
// not depend on how the pairs were found.
struct CandidatePair {
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    bool bIsStatic = false;

    friend constexpr bool operator==(const CandidatePair&, const CandidatePair&) = default;
};

// The box that contains `box` at the start and at the end of a move of `displacement` and everything it
// sweeps in between: what the broad phase should be given for a moving body, so that a pair that meets
// during the step is a candidate.
[[nodiscard]] Aabb SweptBox(const Aabb& box, const DirectX::XMFLOAT3& displacement) noexcept;

// The reference implementation: tests every pair (O(n * (n + s))). Two boxes are candidates when they
// overlap or lie within `margin` of each other on all three axes. `out` is cleared first and keeps its
// capacity, so repeated calls do not allocate once it has grown.
void CollectCandidatePairsBruteForce(std::span<const Aabb> bodyBoxes, std::span<const Aabb> staticBoxes,
    float margin, std::vector<CandidatePair>& out);

[[nodiscard]] bool CollisionFiltersAllow(const CollisionFilter& a, const CollisionFilter& b) noexcept;

} // namespace hollow
