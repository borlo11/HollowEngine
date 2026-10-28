#include "Engine/Renderer/GpuProfiler.h"
#include "Engine/Renderer/GpuTimingValidation.h"

#include <stdexcept>
#include <utility>

namespace hollow {

void GpuProfiler::Enable(ID3D11Device* device, bool enabled) {
    // Repeating Enable(true) must not abandon an already begun disjoint interval.
    if (enabled == enabled_) return;
    if (active_ >= 0) throw std::logic_error("GPU timing must be disabled between complete frames.");
    active_ = -1;
    if (!enabled) {
        enabled_ = false;
        slots_ = {};
        latest_ = {};
        completedHead_ = completedCount_ = 0;
        return;
    }
    if (!device) throw std::invalid_argument("GPU timing requires a Direct3D 11 device.");
    std::array<Slot, 6> created{};
    D3D11_QUERY_DESC description{};
    for (auto& slot : created) {
        description.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
        if (FAILED(device->CreateQuery(&description, slot.disjoint.GetAddressOf()))) {
            throw std::runtime_error("GPU timestamp disjoint queries are unavailable.");
        }
        description.Query = D3D11_QUERY_TIMESTAMP;
        for (auto& timestamp : slot.timestamp) {
            if (FAILED(device->CreateQuery(&description, timestamp.GetAddressOf()))) {
                throw std::runtime_error("GPU timestamp queries are unavailable.");
            }
        }
    }
    slots_ = std::move(created);
    latest_ = {};
    completedHead_ = completedCount_ = 0;
    statistics_ = {};
    frameId_ = 0;
    enabled_ = true;
}

void GpuProfiler::Poll(ID3D11DeviceContext* context) {
    if (!enabled_) return;
    if (!context) throw std::invalid_argument("Polling GPU timing requires an immediate context.");
    for (auto& slot : slots_) {
        if (!slot.pending) continue;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT result{};
        const HRESULT status = context->GetData(slot.disjoint.Get(), &result, sizeof(result), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (status == S_FALSE) continue;
        if (status != S_OK) {
            ++statistics_.queryErrors;
            statistics_.lastQueryError = status;
            slot.pending = false;
            continue;
        }
        if (result.Disjoint || result.Frequency == 0) {
            if (result.Disjoint) ++statistics_.disjointSamples;
            else ++statistics_.invalidSamples;
            slot.pending = false;
            continue;
        }
        std::array<UINT64, 4> ticks{};
        std::array<gpu_timing::ReadStatus, 4> reads{};
        for (std::size_t i = 0; i < ticks.size(); ++i) {
            const HRESULT timestampStatus = context->GetData(slot.timestamp[i].Get(), &ticks[i], sizeof(UINT64),
                D3D11_ASYNC_GETDATA_DONOTFLUSH);
            reads[i] = timestampStatus == S_OK ? gpu_timing::ReadStatus::Ready
                : timestampStatus == S_FALSE ? gpu_timing::ReadStatus::NotReady : gpu_timing::ReadStatus::Error;
            if (reads[i] == gpu_timing::ReadStatus::Error) statistics_.lastQueryError = timestampStatus;
        }
        const auto readiness = gpu_timing::CombineReads(reads);
        if (readiness == gpu_timing::ReadStatus::NotReady) continue;
        slot.pending = false;
        if (readiness == gpu_timing::ReadStatus::Error) {
            ++statistics_.queryErrors;
            continue;
        }
        const auto decoded = gpu_timing::Decode(result.Frequency, false, ticks);
        if (decoded.status != gpu_timing::DecodeStatus::Valid) { ++statistics_.invalidSamples; continue; }
        Publish({true, slot.frameId, decoded.totalMs, decoded.shadowMs, decoded.sceneMs, decoded.postMs,
            result.Frequency, ticks});
    }
}

void GpuProfiler::BeginFrame(ID3D11DeviceContext* context) {
    if (!enabled_) return;
    // Recover a mismatched caller safely instead of abandoning an open query interval.
    if (active_ >= 0) EndFrame(context);
    ++frameId_;
    ++statistics_.attemptedFrames;
    Poll(context);
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        if (!slots_[i].pending) {
            active_ = static_cast<int>(i);
            lastPhase_ = 0;
            slots_[i].frameId = frameId_;
            context->Begin(slots_[i].disjoint.Get());
            context->End(slots_[i].timestamp[0].Get());
            break;
        }
    }
    if (active_ < 0) ++statistics_.skippedNoSlot;
}

void GpuProfiler::Mark(ID3D11DeviceContext* context, unsigned phase) {
    if (active_ < 0) return;
    if (phase <= lastPhase_ || phase >= 4) { ++statistics_.invalidPhaseCalls; return; }
    // Fill omitted phase boundaries at the same submission point, never re-read a timestamp
    // left over from an earlier use of this slot. Repeated/backward marks cannot overwrite it.
    while (lastPhase_ < phase) context->End(slots_[static_cast<std::size_t>(active_)].timestamp[++lastPhase_].Get());
}

void GpuProfiler::EndFrame(ID3D11DeviceContext* context) {
    if (active_ < 0) return;
    while (lastPhase_ < 3) Mark(context, lastPhase_ + 1);
    auto& slot = slots_[static_cast<std::size_t>(active_)];
    context->End(slot.disjoint.Get());
    slot.pending = true;
    ++statistics_.submittedFrames;
    active_ = -1;
}

void GpuProfiler::Publish(const GpuTimings& sample) noexcept {
    ++statistics_.completedSamples;
    if (!latest_.valid || sample.frameId > latest_.frameId) latest_ = sample;
    if (completedCount_ == completed_.size()) { ++statistics_.queueOverflowSamples; return; }
    completed_[(completedHead_ + completedCount_) % completed_.size()] = sample;
    ++completedCount_;
}

std::size_t GpuProfiler::ConsumeCompleted(std::span<GpuTimings> output) noexcept {
    std::size_t count = 0;
    while (count < output.size() && completedCount_ > 0) {
        output[count++] = completed_[completedHead_];
        completedHead_ = (completedHead_ + 1) % completed_.size();
        --completedCount_;
    }
    statistics_.consumedSamples += count;
    return count;
}

GpuProfilerStats GpuProfiler::Statistics() const noexcept {
    auto result = statistics_;
    result.queuedSamples = completedCount_;
    for (const auto& slot : slots_) result.pendingQueries += slot.pending ? 1u : 0u;
    return result;
}

} // namespace hollow
