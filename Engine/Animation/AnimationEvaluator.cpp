#include "Engine/Animation/AnimationEvaluator.h"

#include <algorithm>
#include <cmath>

namespace hollow {

Result<std::vector<Transform>> AnimationEvaluator::Sample(const Skeleton& skeleton,
        const AnimationClip& clip, float timeSeconds, bool loop) {
    if (auto valid = clip.Validate(skeleton); !valid) return valid.GetError();
    if (!std::isfinite(timeSeconds) || timeSeconds < 0.0f) return MakeError(ErrorCode::InvalidArgument, "Sample time must be finite and non-negative.");
    float time = timeSeconds;
    if (loop) time = std::fmod(time, clip.duration);
    else time = std::min(time, clip.duration);
    std::vector<Transform> pose;
    pose.reserve(skeleton.joints.size());
    for (const SkeletonJoint& joint : skeleton.joints) pose.push_back(joint.bindLocal);
    for (const SkeletonTrack& track : clip.tracks) {
        if (track.keys.size() == 1 || time <= track.keys.front().time) {
            pose[track.joint] = track.keys.front().transform;
            continue;
        }
        const auto upper = std::upper_bound(track.keys.begin(), track.keys.end(), time,
            [](float value, const SkeletonKeyframe& key) { return value < key.time; });
        if (upper == track.keys.end()) { pose[track.joint] = track.keys.back().transform; continue; }
        const SkeletonKeyframe& b = *upper;
        const SkeletonKeyframe& a = *(upper - 1);
        const float t = (time - a.time) / (b.time - a.time);
        Transform result = a.transform;
        result.position.x += (b.transform.position.x - a.transform.position.x) * t;
        result.position.y += (b.transform.position.y - a.transform.position.y) * t;
        result.position.z += (b.transform.position.z - a.transform.position.z) * t;
        result.scale.x += (b.transform.scale.x - a.transform.scale.x) * t;
        result.scale.y += (b.transform.scale.y - a.transform.scale.y) * t;
        result.scale.z += (b.transform.scale.z - a.transform.scale.z) * t;
        pose[track.joint] = result;
    }
    return pose;
}

} // namespace hollow
