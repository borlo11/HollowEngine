#include "Engine/Renderer/GpuProfiler.h"
#include "Engine/Renderer/GpuTimingValidation.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <limits>
#include <thread>
#include <vector>

namespace hollow {
// Exercises the exact production publication buffer without faking hardware timing values.
struct GpuProfilerTestAccess {
    static void Publish(GpuProfiler& profiler, std::uint64_t frame) {
        profiler.Publish({true, frame, 6, 1, 2, 3});
    }
    static unsigned LastPhase(const GpuProfiler& profiler) { return profiler.lastPhase_; }
};
} // namespace hollow

using namespace hollow;
using namespace hollow::test;

namespace {
struct HardwareQueries {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    HardwareQueries() {
        D3D_FEATURE_LEVEL feature{};
        const HRESULT result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
            nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), &feature, context.GetAddressOf());
        Require(SUCCEEDED(result), "a real hardware Direct3D 11 device is required for query regression tests");
    }
};

void Finish(GpuProfiler& profiler, ID3D11DeviceContext* context) {
    // A single explicit flush submits this test's final command batch. Production Poll is
    // nonblocking/DONOTFLUSH; the bounded wait below belongs to the test, never to the profiler.
    context->Flush();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (profiler.Statistics().pendingQueries != 0 && std::chrono::steady_clock::now() < deadline) {
        profiler.Poll(context);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    RequireEqual(profiler.Statistics().pendingQueries, std::size_t{0}, "all submitted hardware queries complete within the test deadline");
}
} // namespace

HOLLOW_TEST(GpuTimestampDecodeUsesFrequencyAndIntegerDeltas) {
    constexpr auto base = std::numeric_limits<std::uint64_t>::max() - 10000;
    const auto result = gpu_timing::Decode(1000000, false, {base, base + 1000, base + 3000, base + 6000});
    RequireEqual(result.status, gpu_timing::DecodeStatus::Valid, "large absolute timestamps remain valid");
    RequireNear(result.totalMs, 6, 1e-12, "total uses timestamp frequency rather than refresh period");
    RequireNear(result.shadowMs, 1, 1e-12, "shadow elapsed time");
    RequireNear(result.sceneMs, 2, 1e-12, "scene elapsed time");
    RequireNear(result.postMs, 3, 1e-12, "post elapsed time");
    const auto empty = gpu_timing::Decode(1000000, false, {4, 4, 4, 4});
    RequireEqual(empty.status, gpu_timing::DecodeStatus::Valid, "equal timestamps are legal, not fabricated missing samples");
    RequireNear(empty.totalMs, 0, 0, "empty interval is zero");
}

HOLLOW_TEST(GpuTimestampDecodeRejectsDisjointZeroFrequencyAndInversions) {
    RequireEqual(gpu_timing::Decode(1000, true, {1,2,3,4}).status, gpu_timing::DecodeStatus::Disjoint, "disjoint samples are explicitly rejected");
    RequireEqual(gpu_timing::Decode(0, false, {1,2,3,4}).status, gpu_timing::DecodeStatus::Invalid, "zero frequency cannot divide");
    for (const std::array<std::uint64_t, 4> ticks : {std::array<std::uint64_t,4>{2,1,3,4}, {1,3,2,4}, {1,2,4,3}}) {
        RequireEqual(gpu_timing::Decode(1000, false, ticks).status, gpu_timing::DecodeStatus::Invalid, "each phase boundary must be monotonic");
    }
}

HOLLOW_TEST(GpuQueryReadFailureWinsOverPendingRegardlessOfReadOrder) {
    using Status = gpu_timing::ReadStatus;
    RequireEqual(gpu_timing::CombineReads({Status::Ready,Status::Ready,Status::Ready,Status::Ready}), Status::Ready, "all timestamps ready");
    for (std::size_t waiting = 0; waiting < 4; ++waiting) {
        auto reads = std::array<Status,4>{Status::Ready,Status::Ready,Status::Ready,Status::Ready};
        reads[waiting] = Status::NotReady;
        RequireEqual(gpu_timing::CombineReads(reads), Status::NotReady, "a not-ready sample must be retained");
        for (std::size_t failed = 0; failed < 4; ++failed) {
            auto withFailure = reads;
            withFailure[failed] = Status::Error;
            RequireEqual(gpu_timing::CombineReads(withFailure), Status::Error, "a permanent GetData failure cannot block a ring slot forever");
        }
    }
}

HOLLOW_TEST(GpuCompletedSamplesAreLosslessAcrossPublicationBatchesAndPartialReads) {
    GpuProfiler profiler;
    for (const auto frame : {6u,4u,5u,1u,3u,2u}) GpuProfilerTestAccess::Publish(profiler, frame);
    RequireEqual(profiler.Latest().frameId, std::uint64_t{6}, "Latest remains the newest display snapshot");
    std::array<GpuTimings,2> first{};
    RequireEqual(profiler.ConsumeCompleted(first), std::size_t{2}, "partial consume respects caller capacity");
    RequireEqual(first[0].frameId, std::uint64_t{6}, "completion-order sample retains source frame");
    RequireEqual(first[1].frameId, std::uint64_t{4}, "older completion is preserved even after a newer one");
    std::array<GpuTimings,8> remaining{};
    const auto count = profiler.ConsumeCompleted(remaining);
    RequireEqual(count, std::size_t{4}, "all six ready completions survive, not only the newest");
    const std::array<std::uint64_t,4> expected{5,1,3,2};
    for (std::size_t i = 0; i < count; ++i) RequireEqual(remaining[i].frameId, expected[i], "remaining source IDs are unchanged");
    RequireEqual(profiler.ConsumeCompleted(remaining), std::size_t{0}, "samples are consumed once");
    const auto statistics = profiler.Statistics();
    RequireEqual(statistics.completedSamples, std::uint64_t{6}, "completion count includes every sample");
    RequireEqual(statistics.consumedSamples, std::uint64_t{6}, "consumed count reconciles");
    RequireEqual(statistics.queuedSamples, std::size_t{0}, "queue fully drained");
}

HOLLOW_TEST(GpuCompletedQueueOverflowIsExplicitAndDoesNotOverwriteUnreadEvidence) {
    GpuProfiler profiler;
    for (std::uint64_t frame = 1; frame <= 300; ++frame) GpuProfilerTestAccess::Publish(profiler, frame);
    auto statistics = profiler.Statistics();
    RequireEqual(statistics.completedSamples, std::uint64_t{300}, "all hardware completions are counted");
    RequireEqual(statistics.queuedSamples, std::size_t{256}, "publication queue is bounded");
    RequireEqual(statistics.queueOverflowSamples, std::uint64_t{44}, "every overflow is visible");
    RequireEqual(profiler.Latest().frameId, std::uint64_t{300}, "latest snapshot still progresses on overflow");
    std::array<GpuTimings,256> output{};
    RequireEqual(profiler.ConsumeCompleted(output), output.size(), "all retained samples are readable");
    for (std::size_t i = 0; i < output.size(); ++i) RequireEqual(output[i].frameId, static_cast<std::uint64_t>(i + 1), "unread samples were not overwritten");
    GpuProfilerTestAccess::Publish(profiler, 301);
    RequireEqual(profiler.ConsumeCompleted(output), std::size_t{1}, "ring remains reusable after wraparound");
    RequireEqual(output[0].frameId, std::uint64_t{301}, "new sample after wraparound");
}

HOLLOW_TEST(GpuHardwareQueriesDrainWithoutAnotherFrameAndAssociateExactSourceIds) {
    HardwareQueries hardware;
    GpuProfiler profiler;
    profiler.Enable(hardware.device.Get(), true);
    constexpr std::uint64_t attempts = 48;
    for (std::uint64_t frame = 1; frame <= attempts; ++frame) {
        profiler.BeginFrame(hardware.context.Get());
        RequireEqual(profiler.CurrentFrameId(), frame, "profiler frame IDs count attempts, including backpressure");
        profiler.Mark(hardware.context.Get(), 1);
        profiler.Mark(hardware.context.Get(), 2);
        profiler.Mark(hardware.context.Get(), 3);
        profiler.EndFrame(hardware.context.Get());
    }
    Finish(profiler, hardware.context.Get());
    const auto statistics = profiler.Statistics();
    RequireEqual(statistics.attemptedFrames, attempts, "all attempted frames counted");
    RequireEqual(statistics.submittedFrames + statistics.skippedNoSlot, attempts, "backpressure is accounted for without pretending a GPU sample exists");
    RequireEqual(statistics.queryErrors, std::uint64_t{0}, "no actual query API errors");
    RequireEqual(statistics.invalidSamples, std::uint64_t{0}, "ordered hardware timestamps decode correctly");
    RequireEqual(statistics.completedSamples + statistics.disjointSamples, statistics.submittedFrames, "every submitted query has an explicit outcome");
    Require(statistics.completedSamples > 0, "at least one real hardware timing sample is required");
    std::array<GpuTimings,64> output{};
    const auto count = profiler.ConsumeCompleted(output);
    RequireEqual(static_cast<std::uint64_t>(count), statistics.completedSamples, "all ready GPU samples retained through the final drain");
    std::vector<std::uint64_t> ids;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& timing = output[i];
        Require(timing.valid && timing.frameId > 0 && timing.frameId <= attempts, "hardware sample has a valid original frame ID");
        Require(timing.totalMs >= 0, "elapsed GPU timeline duration is nonnegative");
        Require(timing.frequency > 0, "each sample retains the actual nonzero disjoint query frequency");
        Require(std::is_sorted(timing.timestamps.begin(), timing.timestamps.end()), "raw hardware timestamps are monotonic");
        const auto decoded = gpu_timing::Decode(timing.frequency, false, timing.timestamps);
        RequireNear(timing.totalMs, decoded.totalMs, 1e-12, "published milliseconds match the original hardware tick delta/frequency");
        RequireNear(timing.shadowMs + timing.sceneMs + timing.postMs, timing.totalMs, 1e-6, "phase times cover the total interval");
        ids.push_back(timing.frameId);
    }
    std::sort(ids.begin(), ids.end());
    Require(std::adjacent_find(ids.begin(), ids.end()) == ids.end(), "hardware frames are never published twice");
}

HOLLOW_TEST(GpuHardwarePhaseGapsAndIdempotentEnableCannotReuseStaleTimestamps) {
    HardwareQueries hardware;
    GpuProfiler profiler;
    profiler.Enable(hardware.device.Get(), true);
    profiler.BeginFrame(hardware.context.Get());
    profiler.Enable(hardware.device.Get(), true);
    bool rejectedActiveDisable = false;
    try { profiler.Enable(hardware.device.Get(), false); }
    catch (const std::logic_error&) { rejectedActiveDisable = true; }
    Require(rejectedActiveDisable, "disabling inside an open query interval must not abandon it");
    profiler.Mark(hardware.context.Get(), 2);
    RequireEqual(GpuProfilerTestAccess::LastPhase(profiler), 2u, "phase gap is filled in the current query slot");
    profiler.Mark(hardware.context.Get(), 1);
    profiler.Mark(hardware.context.Get(), 2);
    profiler.Mark(hardware.context.Get(), 4);
    profiler.EndFrame(hardware.context.Get());
    Finish(profiler, hardware.context.Get());
    const auto statistics = profiler.Statistics();
    RequireEqual(statistics.submittedFrames, std::uint64_t{1}, "repeated enable did not abandon the active disjoint interval");
    RequireEqual(statistics.invalidPhaseCalls, std::uint64_t{3}, "backward, duplicate and invalid boundaries are diagnosed");
    RequireEqual(statistics.invalidSamples + statistics.queryErrors, std::uint64_t{0}, "completed boundaries are all from this slot use");
    RequireEqual(statistics.completedSamples + statistics.disjointSamples, std::uint64_t{1}, "frame has an explicit completion outcome");
    profiler.Enable(hardware.device.Get(), false);
    profiler.Enable(hardware.device.Get(), true);
    RequireEqual(profiler.CurrentFrameId(), std::uint64_t{0}, "a new enabled session starts with explicit ID origin");
    RequireEqual(profiler.Statistics().attemptedFrames, std::uint64_t{0}, "new session counters reset");
    Require(!profiler.Latest().valid, "new session has no stale latest sample");
}

int main(int argc, char** argv) { return RunAll("HollowGpuProfilerTests", argc, argv); }
