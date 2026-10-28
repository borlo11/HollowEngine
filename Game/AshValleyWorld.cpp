#include "Game/AshValleyWorld.h"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace hollow::ashvalley {
namespace {

constexpr std::size_t kMaximumSaveBytes = 16 * 1024;
constexpr float kMaximumPoseCoordinate = 10000.0f;
constexpr std::array<std::array<float, 3>, 5> kInteractionPositions{{
    {0.0f, 0.9f, 0.0f}, {0.0f, 0.9f, 16.0f}, {0.0f, 0.9f, 32.0f},
    {0.0f, 0.9f, 48.0f}, {0.0f, 0.9f, 64.0f}}};
constexpr std::array<std::string_view, 5> kZoneNames{
    "Old Route 19 & Ranger Outpost", "Hollow Creek & Covered Bridge",
    "Miller's Homestead", "Blackridge Siding", "Firewatch Tower & Summit Overlook"};
constexpr std::array<std::string_view, 5> kObjectiveNames{
    "Recover the lantern and radio at the Ranger Outpost",
    "Restore power at Hollow Creek",
    "Find the homestead key and journal",
    "Unlock the Blackridge distribution panel",
    "Activate the Firewatch transmitter"};

bool ValidZone(Zone value) noexcept {
    return static_cast<std::size_t>(value) < kZoneNames.size();
}

bool ParseUnsigned(std::string_view text, std::size_t& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool ValidPoseValue(float value) noexcept {
    return std::isfinite(value) && std::abs(value) <= kMaximumPoseCoordinate;
}

bool ParsePoseValue(std::string_view text, float& value) noexcept {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size()
        && ValidPoseValue(value);
}

bool ParsePosition(std::string_view text, std::array<float, 3>& position) noexcept {
    for (std::size_t index = 0; index < position.size(); ++index) {
        const std::size_t comma = text.find(',');
        if ((index < 2 && comma == std::string_view::npos)
                || (index == 2 && comma != std::string_view::npos)) {
            return false;
        }
        const auto component = index < 2 ? text.substr(0, comma) : text;
        if (!ParsePoseValue(component, position[index])) return false;
        if (index < 2) text.remove_prefix(comma + 1);
    }
    return true;
}

} // namespace

ValleyWorld::ValleyWorld() = default;

bool ValleyWorld::CompleteObjective(std::size_t index) noexcept {
    if (index >= state_.objectives.size()) {
        return false;
    }
    const bool changed = !state_.objectives[index];
    state_.objectives[index] = true;
    return changed;
}

bool ValleyWorld::HasItem(std::size_t index) const noexcept {
    return index < state_.inventory.size() && state_.inventory[index];
}

bool ValleyWorld::GiveItem(std::size_t index) noexcept {
    if (index >= state_.inventory.size()) {
        return false;
    }
    const bool changed = !state_.inventory[index];
    state_.inventory[index] = true;
    return changed;
}

bool ValleyWorld::SetZone(Zone zone) noexcept {
    if (!ValidZone(zone)) {
        return false;
    }
    state_.zone = zone;
    return true;
}

bool ValleyWorld::SetPlayerPose(const std::array<float, 3>& position, float yaw) noexcept {
    if (!ValidPoseValue(yaw)) return false;
    for (float coordinate : position) {
        if (!ValidPoseValue(coordinate)) return false;
    }
    state_.playerPosition = position;
    state_.playerYaw = yaw;
    std::size_t zone = 0;
    while (zone + 1 < kInteractionPositions.size()
            && position[2] >= kInteractionPositions[zone][2] + 8.0f) {
        ++zone;
    }
    state_.zone = static_cast<Zone>(zone);
    return true;
}

bool ValleyWorld::Interact() noexcept {
    for (std::size_t index = 0; index < state_.objectives.size(); ++index) {
        if (state_.objectives[index]) continue;
        const auto& target = kInteractionPositions[index];
        const float x = state_.playerPosition[0] - target[0];
        const float z = state_.playerPosition[2] - target[2];
        if (x * x + z * z > 2.5f * 2.5f
                || std::abs(state_.playerPosition[1] - target[1]) > 2.0f) {
            return false;
        }
        state_.objectives[index] = true;
        state_.worldFlags[index] = true;
        switch (index) {
        case 0: state_.inventory[0] = true; state_.inventory[1] = true; break;
        case 1: state_.inventory[2] = true; break;
        case 2: state_.inventory[3] = true; state_.inventory[4] = true; break;
        case 3: state_.inventory[5] = true; break;
        case 4: state_.inventory[6] = true; break;
        default: break;
        }
        return true;
    }
    return false;
}

std::string ValleyWorld::Save() const {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<float>::max_digits10);
    output << "version=1 zone=" << static_cast<unsigned>(state_.zone)
           << " weather=" << static_cast<unsigned>(state_.weather)
           << " time=" << static_cast<unsigned>(state_.time)
           << " position=" << state_.playerPosition[0] << ',' << state_.playerPosition[1] << ','
           << state_.playerPosition[2] << " yaw=" << state_.playerYaw << " objectives=";
    for (bool value : state_.objectives) output << (value ? '1' : '0');
    output << " inventory=";
    for (bool value : state_.inventory) output << (value ? '1' : '0');
    output << " world=";
    for (bool value : state_.worldFlags) output << (value ? '1' : '0');
    return output.str();
}

Result<void> ValleyWorld::Load(std::string_view text) {
    if (text.size() > kMaximumSaveBytes) {
        return MakeError(ErrorCode::ResourceLimit, "Ash Valley save exceeds the size limit.");
    }
    // Parse a fresh candidate and commit only after every required field validates.
    ValleyState loaded{};
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    constexpr std::array<std::string_view, 9> fields{
        "zone", "weather", "time", "position", "yaw", "objectives", "inventory", "world", "version"};
    std::array<bool, fields.size()> seen{};
    std::string token;
    while (input >> token) {
        const std::size_t equals = token.find('=');
        if (equals == std::string::npos || equals == 0) {
            return MakeError(ErrorCode::CorruptData, "Ash Valley save contains an invalid token.");
        }
        const std::string key = token.substr(0, equals);
        const std::string value = token.substr(equals + 1);
        std::size_t fieldIndex = 0;
        while (fieldIndex < fields.size() && fields[fieldIndex] != key) ++fieldIndex;
        if (fieldIndex == fields.size()) {
            return MakeError(ErrorCode::Unsupported, "Ash Valley save contains unknown field: " + key);
        }
        if (seen[fieldIndex]) {
            return MakeError(ErrorCode::CorruptData, "Ash Valley save contains a duplicate field: " + key);
        }
        seen[fieldIndex] = true;
        std::size_t number = 0;
        if (key == "version") {
            if (!ParseUnsigned(value, number)) {
                return MakeError(ErrorCode::CorruptData, "Ash Valley save has an invalid version.");
            }
            if (number != 1) {
                return MakeError(ErrorCode::Unsupported, "Ash Valley save version is not supported.");
            }
        } else if (key == "zone" || key == "weather" || key == "time") {
            if (!ParseUnsigned(value, number) || (key == "zone" && number >= 5)
                    || (key == "weather" && number >= 4) || (key == "time" && number >= 4)) {
                return MakeError(ErrorCode::CorruptData, "Ash Valley save has an invalid enum value.");
            }
            if (key == "zone") loaded.zone = static_cast<Zone>(number);
            if (key == "weather") loaded.weather = static_cast<Weather>(number);
            if (key == "time") loaded.time = static_cast<TimeOfDay>(number);
        } else if (key == "objectives" || key == "inventory" || key == "world") {
            const std::size_t expected = key == "inventory" ? loaded.inventory.size()
                : key == "world" ? loaded.worldFlags.size() : loaded.objectives.size();
            if (value.size() != expected) {
                return MakeError(ErrorCode::CorruptData, "Ash Valley save has an invalid flag array.");
            }
            for (char flag : value) {
                if (flag != '0' && flag != '1') {
                    return MakeError(ErrorCode::CorruptData, "Ash Valley save has a non-boolean flag.");
                }
            }
            if (key == "objectives") for (std::size_t i = 0; i < expected; ++i) loaded.objectives[i] = value[i] == '1';
            if (key == "inventory") for (std::size_t i = 0; i < expected; ++i) loaded.inventory[i] = value[i] == '1';
            if (key == "world") for (std::size_t i = 0; i < expected; ++i) loaded.worldFlags[i] = value[i] == '1';
        } else if (key == "position") {
            if (!ParsePosition(value, loaded.playerPosition)) {
                return MakeError(ErrorCode::CorruptData, "Ash Valley save has an invalid position.");
            }
        } else if (key == "yaw") {
            if (!ParsePoseValue(value, loaded.playerYaw)) {
                return MakeError(ErrorCode::CorruptData, "Ash Valley save has an invalid yaw.");
            }
        }
    }
    // The complete pre-version format is accepted for existing saves; partial saves never are.
    for (std::size_t index = 0; index < fields.size() - 1; ++index) {
        if (!seen[index]) {
            return MakeError(ErrorCode::CorruptData, "Ash Valley save is missing required field: "
                + std::string(fields[index]));
        }
    }
    state_ = loaded;
    return {};
}

Result<void> ValleyWorld::SaveToFile(const std::filesystem::path& path) const {
    if (path.empty() || path.filename().empty()) {
        return MakeError(ErrorCode::InvalidArgument, "Ash Valley save path must name a file.");
    }
    static std::atomic<std::uint64_t> sequence{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path temporary = path;
    temporary += ".tmp." + std::to_string(stamp) + "." + std::to_string(sequence.fetch_add(1));
    const auto cleanup = [&temporary] {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
    };
    const std::string data = Save();
#ifdef _WIN32
    // The temporary file is a sibling, so replacement remains on the same volume.
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return MakeError(ErrorCode::IoError, "Cannot create the temporary Ash Valley save file.");
    }
    DWORD written = 0;
    const bool writeOk = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr)
        && written == static_cast<DWORD>(data.size());
    const bool flushOk = writeOk && FlushFileBuffers(file);
    const bool closeOk = CloseHandle(file) != FALSE;
    if (!writeOk || !flushOk || !closeOk) {
        cleanup();
        return MakeError(ErrorCode::IoError, "Cannot write the complete Ash Valley save file.");
    }
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        cleanup();
        return MakeError(ErrorCode::IoError, "Cannot replace the Ash Valley save file.");
    }
#else
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) {
        return MakeError(ErrorCode::IoError, "Cannot create the temporary Ash Valley save file.");
    }
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    output.flush();
    const bool writeOk = output.good();
    output.close();
    if (!writeOk || output.fail()) {
        cleanup();
        return MakeError(ErrorCode::IoError, "Cannot write the complete Ash Valley save file.");
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error) {
        cleanup();
        return MakeError(ErrorCode::IoError, "Cannot replace the Ash Valley save file: " + error.message());
    }
#endif
    return {};
}

Result<void> ValleyWorld::LoadFromFile(const std::filesystem::path& path) {
    if (path.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "Ash Valley save path must name a file.");
    }
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error) {
        const auto code = error == std::errc::no_such_file_or_directory ? ErrorCode::NotFound : ErrorCode::IoError;
        return MakeError(code, "Cannot read the Ash Valley save file: " + error.message());
    }
    if (size > kMaximumSaveBytes) {
        return MakeError(ErrorCode::ResourceLimit, "Ash Valley save exceeds the size limit.");
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return MakeError(ErrorCode::IoError, "Cannot open the Ash Valley save file.");
    }
    std::string data(static_cast<std::size_t>(size), '\0');
    input.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (input.gcount() != static_cast<std::streamsize>(data.size()) || input.bad()
            || input.peek() != std::char_traits<char>::eof()) {
        return MakeError(ErrorCode::IoError, "Cannot read the complete Ash Valley save file.");
    }
    return Load(data);
}

std::string_view ValleyWorld::ZoneName(Zone zone) noexcept {
    return ValidZone(zone) ? kZoneNames[static_cast<std::size_t>(zone)] : "Unknown zone";
}

std::string_view ValleyWorld::ObjectiveName(std::size_t index) noexcept {
    return index < kObjectiveNames.size() ? kObjectiveNames[index] : "Unknown objective";
}

std::array<float, 3> ValleyWorld::InteractionPosition(std::size_t index) noexcept {
    return index < kInteractionPositions.size() ? kInteractionPositions[index] : std::array<float, 3>{};
}

} // namespace hollow::ashvalley
