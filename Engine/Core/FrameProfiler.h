#pragma once
#include "Engine/Core/Result.h"
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
namespace hollow {
class FrameProfiler final {
public:
    class Scope final {
    public:
        Scope(FrameProfiler& owner, std::string name) : owner_(owner), name_(std::move(name)), start_(Clock::now()) {}
        ~Scope() { owner_.Record(name_, std::chrono::duration<double, std::milli>(Clock::now() - start_).count()); }
    private:
        using Clock = std::chrono::steady_clock;
        FrameProfiler& owner_; std::string name_; Clock::time_point start_;
    };
    void BeginFrame() noexcept { ++frames_; }
    [[nodiscard]] Scope Measure(std::string name) { return Scope(*this, std::move(name)); }
    [[nodiscard]] double LastMilliseconds(std::string_view name) const { auto it = last_.find(std::string(name)); return it == last_.end() ? 0.0 : it->second; }
    [[nodiscard]] std::uint64_t Frames() const noexcept { return frames_; }
private:
    using Clock = std::chrono::steady_clock;
    void Record(const std::string& name, double ms) { last_[name] = ms; }
    std::uint64_t frames_ = 0;
    std::unordered_map<std::string, double> last_;
};
}
