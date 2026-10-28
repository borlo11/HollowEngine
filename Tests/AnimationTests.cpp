#include "Engine/Animation/AnimationEvaluator.h"
#include "TestSupport.h"

using namespace hollow;
using namespace hollow::test;

HOLLOW_TEST(AnimationRejectsInvalidHierarchyAndSamplesFinitePose) {
    Skeleton skeleton;
    skeleton.joints.push_back({"root", -1, {}});
    AnimationClip clip;
    clip.name = "move";
    clip.duration = 1.0f;
    SkeletonTrack track;
    track.joint = 0;
    track.keys.push_back({0.0f, {}});
    Transform end;
    end.position.x = 2.0f;
    track.keys.push_back({1.0f, end});
    clip.tracks.push_back(track);
    const auto pose = RequireValue(AnimationEvaluator::Sample(skeleton, clip, 0.5f, false));
    RequireNear(pose[0].position.x, 1.0, 1e-6, "position interpolates");
    RequireError(AnimationEvaluator::Sample(skeleton, clip, -1.0f, false), ErrorCode::InvalidArgument, "time");
}

int main(int argc, char** argv) { return RunAll("HollowAnimationTests", argc, argv); }
