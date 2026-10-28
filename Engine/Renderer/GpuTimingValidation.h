#pragma once

#include <array>
#include <cstdint>

namespace hollow::gpu_timing {

enum class ReadStatus { Ready, NotReady, Error };

// An error must win over an incomplete read, otherwise a failed timestamp can occupy a query
// ring slot forever. Kept independent of Direct3D so every combination can be regression tested.
[[nodiscard]] constexpr ReadStatus CombineReads(const std::array<ReadStatus, 4>& reads) noexcept {
    bool incomplete = false;
    for (const auto read : reads) {
        if (read == ReadStatus::Error) return ReadStatus::Error;
        incomplete = incomplete || read == ReadStatus::NotReady;
    }
    return incomplete ? ReadStatus::NotReady : ReadStatus::Ready;
}

enum class DecodeStatus { Valid, Disjoint, Invalid };

struct DecodedTimestamps {
    DecodeStatus status = DecodeStatus::Invalid;
    double totalMs = 0;
    double shadowMs = 0;
    double sceneMs = 0;
    double postMs = 0;
};

[[nodiscard]] inline DecodedTimestamps Decode(std::uint64_t frequency, bool disjoint,
        const std::array<std::uint64_t, 4>& ticks) noexcept {
    if (disjoint) return {DecodeStatus::Disjoint};
    if (frequency == 0 || ticks[0] > ticks[1] || ticks[1] > ticks[2] || ticks[2] > ticks[3]) return {};
    // Subtract integers before converting: large absolute hardware timestamps lose low bits
    // when converted to double first. Equal stamps are legal for an empty/very short phase.
    const double factor = 1000.0 / static_cast<double>(frequency);
    return {DecodeStatus::Valid, static_cast<double>(ticks[3] - ticks[0]) * factor,
        static_cast<double>(ticks[1] - ticks[0]) * factor,
        static_cast<double>(ticks[2] - ticks[1]) * factor,
        static_cast<double>(ticks[3] - ticks[2]) * factor};
}

} // namespace hollow::gpu_timing
