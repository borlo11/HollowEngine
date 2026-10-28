#include "Engine/Animation/Skeleton.h"

#include <cmath>

namespace hollow {

Result<void> Skeleton::Validate() const {
    if (joints.empty()) return MakeError(ErrorCode::InvalidArgument, "A skeleton needs at least one joint.");
    for (std::size_t i = 0; i < joints.size(); ++i) {
        if (!NormalizeTransform(joints[i].bindLocal)) return MakeError(ErrorCode::InvalidArgument, "Invalid joint bind transform.");
        if (joints[i].parent < -1 || joints[i].parent >= static_cast<std::int32_t>(i)) {
            return MakeError(ErrorCode::CorruptData, "Joint parents must form an ordered acyclic hierarchy.");
        }
    }
    return {};
}

Result<void> AnimationClip::Validate(const Skeleton& skeleton) const {
    if (!std::isfinite(duration) || duration <= 0.0f) return MakeError(ErrorCode::InvalidArgument, "Clip duration must be finite and positive.");
    if (auto valid = skeleton.Validate(); !valid) return valid;
    for (const SkeletonTrack& track : tracks) {
        if (track.joint >= skeleton.joints.size() || track.keys.empty()) return MakeError(ErrorCode::CorruptData, "Invalid animation track.");
        float previous = -1.0f;
        for (const SkeletonKeyframe& key : track.keys) {
            if (!std::isfinite(key.time) || key.time < 0.0f || key.time > duration || key.time < previous
                    || !NormalizeTransform(key.transform)) {
                return MakeError(ErrorCode::CorruptData, "Animation keys must be finite, ordered, and within the clip.");
            }
            previous = key.time;
        }
    }
    return {};
}

} // namespace hollow
