#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <span>

namespace hollow {

struct GpuTimings {
    bool valid = false;
    std::uint64_t frameId = 0;
    double totalMs = 0;
    double shadowMs = 0;
    double sceneMs = 0;
    double postMs = 0;
    std::uint64_t frequency = 0;
    std::array<std::uint64_t, 4> timestamps{};
};

struct GpuProfilerStats {
    std::uint64_t attemptedFrames = 0;
    std::uint64_t submittedFrames = 0;
    std::uint64_t completedSamples = 0;
    std::uint64_t consumedSamples = 0;
    std::uint64_t skippedNoSlot = 0;
    std::uint64_t disjointSamples = 0;
    std::uint64_t invalidSamples = 0;
    std::uint64_t queryErrors = 0;
    std::uint64_t queueOverflowSamples = 0;
    std::uint64_t invalidPhaseCalls = 0;
    std::size_t pendingQueries = 0;
    std::size_t queuedSamples = 0;
    HRESULT lastQueryError = S_OK;
};

// Optional asynchronous timestamps on the immediate context, used from the renderer thread.
// Poll/GetData never flush or wait. Times are elapsed GPU-timeline intervals between ordered
// timestamp commands: they may include GPU stalls or CPU/driver submission starvation, and are
// not a physical GPU-busy counter. The renderer closes this interval before Present.
// Latest is a display snapshot; consumers measuring distributions must drain ConsumeCompleted.
class GpuProfiler final {
public:
    void Enable(ID3D11Device* device, bool enabled);
    void BeginFrame(ID3D11DeviceContext* context);
    void Mark(ID3D11DeviceContext* context, unsigned phase);
    void EndFrame(ID3D11DeviceContext* context);
    void Poll(ID3D11DeviceContext* context);
    [[nodiscard]] std::size_t ConsumeCompleted(std::span<GpuTimings> output) noexcept;
    [[nodiscard]] GpuProfilerStats Statistics() const noexcept;
    [[nodiscard]] std::uint64_t CurrentFrameId() const noexcept { return frameId_; }
    [[nodiscard]] const GpuTimings& Latest() const noexcept { return latest_; }

private:
    friend struct GpuProfilerTestAccess;
    void Publish(const GpuTimings& sample) noexcept;
    struct Slot {
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
        std::array<Microsoft::WRL::ComPtr<ID3D11Query>, 4> timestamp;
        std::uint64_t frameId = 0;
        bool pending = false;
    };
    std::array<Slot, 6> slots_{};
    // Bounded storage avoids allocations in measured frames. Overflow is reported, never silent.
    std::array<GpuTimings, 256> completed_{};
    std::size_t completedHead_ = 0;
    std::size_t completedCount_ = 0;
    GpuProfilerStats statistics_{};
    GpuTimings latest_{};
    std::uint64_t frameId_ = 0;
    int active_ = -1;
    bool enabled_ = false;
    unsigned lastPhase_ = 0;
};

} // namespace hollow
