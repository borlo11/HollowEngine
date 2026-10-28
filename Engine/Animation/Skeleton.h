#pragma once

#include "Engine/Core/Result.h"
#include "Engine/World/Transform.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace hollow {

struct SkeletonJoint {
    std::string name;
    std::int32_t parent = -1;
    Transform bindLocal{};
};

struct Skeleton {
    std::vector<SkeletonJoint> joints;
    [[nodiscard]] Result<void> Validate() const;
};

struct SkeletonKeyframe {
    float time = 0.0f;
    Transform transform{};
};

struct SkeletonTrack {
    std::uint32_t joint = 0;
    std::vector<SkeletonKeyframe> keys;
};

struct AnimationClip {
    std::string name;
    float duration = 0.0f;
    std::vector<SkeletonTrack> tracks;
    [[nodiscard]] Result<void> Validate(const Skeleton& skeleton) const;
};

} // namespace hollow
