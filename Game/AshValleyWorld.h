#pragma once

#include "Engine/Core/Result.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace hollow::ashvalley {

enum class Zone : std::uint8_t {
    OldRoute19 = 0,
    HollowCreek,
    MillersHomestead,
    BlackridgeSiding,
    FirewatchSummit,
};

enum class Weather : std::uint8_t { Clear, AppalachianFog, AutumnWind, LightRain };
enum class TimeOfDay : std::uint8_t { Dawn, Day, Sunset, Night };

struct ValleyState {
    Zone zone = Zone::OldRoute19;
    Weather weather = Weather::Clear;
    TimeOfDay time = TimeOfDay::Dawn;
    std::array<float, 3> playerPosition{0.0f, 0.0f, 0.0f};
    float playerYaw = 0.0f;
    std::array<bool, 5> objectives{};
    std::array<bool, 8> inventory{};
    std::array<bool, 5> worldFlags{};
};

class ValleyWorld final {
public:
    ValleyWorld();

    [[nodiscard]] const ValleyState& State() const noexcept { return state_; }
    [[nodiscard]] bool CompleteObjective(std::size_t index) noexcept;
    [[nodiscard]] bool HasItem(std::size_t index) const noexcept;
    [[nodiscard]] bool GiveItem(std::size_t index) noexcept;
    [[nodiscard]] bool SetZone(Zone zone) noexcept;
    [[nodiscard]] bool SetPlayerPose(const std::array<float, 3>& position, float yaw) noexcept;
    [[nodiscard]] bool Interact() noexcept;
    void SetWeather(Weather weather) noexcept { state_.weather = weather; }
    void SetTime(TimeOfDay time) noexcept { state_.time = time; }

    [[nodiscard]] std::string Save() const;
    [[nodiscard]] Result<void> Load(std::string_view text);
    [[nodiscard]] Result<void> SaveToFile(const std::filesystem::path& path) const;
    [[nodiscard]] Result<void> LoadFromFile(const std::filesystem::path& path);

    [[nodiscard]] static std::string_view ZoneName(Zone zone) noexcept;
    [[nodiscard]] static std::string_view ObjectiveName(std::size_t index) noexcept;
    [[nodiscard]] static std::array<float, 3> InteractionPosition(std::size_t index) noexcept;

private:
    ValleyState state_{};
};

} // namespace hollow::ashvalley
