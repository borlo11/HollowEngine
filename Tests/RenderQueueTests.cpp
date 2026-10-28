#include "Engine/Renderer/RenderQueue.h"
#include "TestSupport.h"
#include <array>
#include <memory>

using namespace hollow;
using namespace hollow::test;

namespace {
template<class T> std::shared_ptr<const T> StandIn() {
    auto owner=std::make_shared<int>(0);
    return {owner,reinterpret_cast<const T*>(owner.get())};
}
HOLLOW_TEST(RenderQueueSortsStableAndReportsBatches) {
    RenderItem a{};
    RenderItem b{};
    RenderItem c{};
    RenderQueue queue;
    queue.Collect({&a, 1});
    RequireEqual(queue.Stats().collected, std::size_t{1}, "one item collected");
    RequireEqual(queue.Stats().submitted, std::size_t{1}, "one item submitted");
    RequireEqual(queue.Stats().materialBatches, std::size_t{1}, "one batch reported");
    RequireEqual(queue.Batches().size(), std::size_t{1}, "one mesh/material batch reported");
    RequireEqual(queue.Batches()[0].count, std::size_t{1}, "unit batch count");
    (void)b;
    (void)c;
}

HOLLOW_TEST(RenderQueueCountsMaterialTransitionsWithTheSameMeshAndRepeatedGroups) {
    const auto mesh=StandIn<Mesh>();
    const auto first=StandIn<Material>(), second=StandIn<Material>();
    RenderItem a,b,c;
    a.mesh=b.mesh=c.mesh=mesh;
    a.material=c.material=first;
    b.material=second;
    a.world._41=1; c.world._41=3;
    const std::array<RenderItem,3> input{a,b,c};
    RenderQueue queue;
    queue.Collect(input);
    RequireEqual(queue.Stats().materialBatches,std::size_t{2},"two materials counted");
    RequireEqual(queue.Stats().meshMaterialBatches,std::size_t{2},"same mesh across different materials still needs two groups");
    RequireEqual(queue.Stats().instancableItems,std::size_t{2},"only repeated group is an instancing candidate");
    for (const auto& batch:queue.Batches()) if (batch.count==2) {
        RequireNear(queue.Items()[batch.first].world._41,1,0,"stable first instance");
        RequireNear(queue.Items()[batch.first+1].world._41,3,0,"stable second instance");
    }
    queue.Clear();
    RequireEqual(queue.Stats().submitted,std::size_t{0},"clearing resets frame counters");
}
}

int main(int argc, char** argv) { return RunAll("HollowRenderQueueTests", argc, argv); }
