#pragma once

#include "Engine/Animation/Skeleton.h"

#include <span>
#include <vector>

namespace hollow {

class AnimationEvaluator final {
public:
    [[nodiscard]] static Result<std::vector<Transform>> Sample(const Skeleton& skeleton,
        const AnimationClip& clip, float timeSeconds, bool loop);
};

} // namespace hollow
