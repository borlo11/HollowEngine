#include "Game/AshValleyWorld.h"
#include "TestSupport.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <limits>
#include <locale>

using namespace hollow;
using namespace hollow::test;
using namespace hollow::ashvalley;

namespace {

std::string ReplaceField(std::string text, std::string_view key, std::string_view value) {
    const std::size_t begin = text.find(std::string(key) + '=');
    Require(begin != std::string::npos, "test field exists");
    const std::size_t end = text.find(' ', begin);
    text.replace(begin, (end == std::string::npos ? text.size() : end) - begin,
        std::string(key) + '=' + std::string(value));
    return text;
}

class SaveDirectory final {
public:
    SaveDirectory() {
        static std::atomic<unsigned> sequence{0};
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("HollowAshValleySaveTests-"
            + std::to_string(stamp) + '-' + std::to_string(sequence.fetch_add(1)));
        Require(std::filesystem::create_directory(path), "create isolated test directory");
    }
    ~SaveDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    std::filesystem::path path;
};

class CommaDecimal final : public std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
};

class ScopedCommaLocale final {
public:
    ScopedCommaLocale() : original_(std::locale()) {
        std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    }
    ~ScopedCommaLocale() { std::locale::global(original_); }
private:
    std::locale original_;
};

} // namespace

HOLLOW_TEST(AshValleyWorld_HasFiveNamedZonesAndObjectives) {
    ValleyWorld world;
    RequireEqual(ValleyWorld::ZoneName(Zone::OldRoute19), std::string_view("Old Route 19 & Ranger Outpost"), "zone 1");
    RequireEqual(ValleyWorld::ZoneName(Zone::FirewatchSummit), std::string_view("Firewatch Tower & Summit Overlook"), "zone 5");
    Require(!world.CompleteObjective(99), "invalid objective rejected");
    Require(world.CompleteObjective(0), "objective starts incomplete");
    Require(!world.CompleteObjective(0), "objective completion is idempotent");
}

HOLLOW_TEST(AshValleyWorld_SaveLoadRoundTripsProgression) {
    ValleyWorld source;
    const std::array<float, 3> position{1.23456776f, 0.9f, 48.123455f};
    constexpr float yaw = 0.123456791f;
    Require(source.SetPlayerPose(position, yaw), "pose accepted");
    Require(source.SetZone(Zone::BlackridgeSiding), "zone accepted");
    source.SetWeather(Weather::AutumnWind);
    source.SetTime(TimeOfDay::Sunset);
    Require(source.GiveItem(2), "item accepted");
    Require(source.CompleteObjective(3), "objective accepted");
    const std::string saved = source.Save();
    Require(saved.starts_with("version=1 "), "new saves identify their format version");

    ValleyWorld restored;
    RequireOk(restored.Load(saved));
    RequireEqual(restored.State().zone, Zone::BlackridgeSiding, "zone restored");
    RequireEqual(restored.State().weather, Weather::AutumnWind, "weather restored");
    RequireEqual(restored.State().time, TimeOfDay::Sunset, "time restored");
    Require(restored.HasItem(2), "inventory restored");
    Require(restored.State().objectives[3], "objective restored");
    RequireEqual(restored.State().playerPosition, position, "position round trips exactly");
    RequireEqual(restored.State().playerYaw, yaw, "yaw round trips exactly");
}

HOLLOW_TEST(AshValleyWorld_RejectsMalformedSavesWithoutMutatingState) {
    ValleyWorld world;
    RequireError(world.Load("zone=4 objectives=bad"), ErrorCode::CorruptData, "invalid flag array");
    RequireEqual(world.State().zone, Zone::OldRoute19, "state remains unchanged");
}

HOLLOW_TEST(AshValleyWorld_InteractionsRequireOrderedNearbyObjectives) {
    ValleyWorld world;
    Require(world.SetPlayerPose(ValleyWorld::InteractionPosition(4), 0.0f), "summit pose accepted");
    Require(!world.Interact(), "cannot activate transmitter before restoring the valley");
    Require(!world.State().objectives[4], "skipped objective remains incomplete");
    for (std::size_t index = 0; index < 5; ++index) {
        Require(world.SetPlayerPose(ValleyWorld::InteractionPosition(index), 0.0f), "objective pose accepted");
        RequireEqual(world.State().zone, static_cast<Zone>(index), "pose selects objective zone");
        Require(world.Interact(), "next nearby objective completes");
        Require(world.State().objectives[index], "objective recorded");
        Require(world.State().worldFlags[index], "world change recorded");
        Require(!world.Interact(), "repeated interaction cannot complete a distant objective");
    }
    for (std::size_t item = 0; item < 7; ++item) {
        Require(world.HasItem(item), "progression grants equipment and quest items");
    }
    Require(!world.HasItem(7), "unused inventory slot remains empty");
    Require(!world.Interact(), "completed valley has no repeatable rewards");
}

HOLLOW_TEST(AshValleyWorld_InteractionsUseHorizontalAndVerticalReach) {
    ValleyWorld world;
    Require(world.SetPlayerPose({2.0f, 0.9f, 2.0f}, 0.0f), "diagonal pose accepted");
    Require(!world.Interact(), "diagonal distance outside interaction radius");
    Require(world.SetPlayerPose({0.0f, 3.0f, 0.0f}, 0.0f), "high pose accepted");
    Require(!world.Interact(), "objective cannot be reached from too far above it");
    Require(world.SetPlayerPose({2.5f, 0.9f, 0.0f}, 0.0f), "boundary pose accepted");
    Require(world.Interact(), "horizontal interaction boundary is inclusive");
    Require(world.HasItem(0) && world.HasItem(1), "outpost provides lantern and radio");
}

HOLLOW_TEST(AshValleyWorld_PlayerPoseSelectsZoneAndRejectsInvalidValues) {
    ValleyWorld world;
    Require(world.SetPlayerPose({0.0f, 0.9f, 7.99f}, 1.0f), "route pose accepted");
    RequireEqual(world.State().zone, Zone::OldRoute19, "route before boundary");
    Require(world.SetPlayerPose({0.0f, 0.9f, 8.0f}, 1.0f), "creek boundary accepted");
    RequireEqual(world.State().zone, Zone::HollowCreek, "creek at boundary");
    Require(world.SetPlayerPose({0.0f, 0.9f, 24.0f}, 1.0f), "homestead boundary accepted");
    RequireEqual(world.State().zone, Zone::MillersHomestead, "homestead at boundary");
    Require(world.SetPlayerPose({0.0f, 0.9f, 40.0f}, 1.0f), "siding boundary accepted");
    RequireEqual(world.State().zone, Zone::BlackridgeSiding, "siding at boundary");
    Require(world.SetPlayerPose({0.0f, 0.9f, 56.0f}, 1.0f), "summit boundary accepted");
    RequireEqual(world.State().zone, Zone::FirewatchSummit, "summit at boundary");
    const std::string before = world.Save();
    Require(!world.SetPlayerPose({std::numeric_limits<float>::infinity(), 0.9f, 0.0f}, 0.0f), "infinite position rejected");
    Require(!world.SetPlayerPose({0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f}, 0.0f), "NaN position rejected");
    Require(!world.SetPlayerPose({10001.0f, 0.9f, 0.0f}, 0.0f), "unbounded position rejected");
    Require(!world.SetPlayerPose({0.0f, 0.9f, 0.0f}, std::numeric_limits<float>::infinity()), "infinite yaw rejected");
    Require(!world.SetPlayerPose({0.0f, 0.9f, 0.0f}, 10001.0f), "unbounded yaw rejected");
    RequireEqual(world.Save(), before, "rejected poses preserve all state");
}

HOLLOW_TEST(AshValleyWorld_SaveFormatAcceptsOnlyCompleteSupportedVersions) {
    ValleyWorld source;
    Require(source.SetPlayerPose({0.0f, 0.9f, 0.0f}, 0.25f), "pose accepted");
    Require(source.Interact(), "outpost completed");
    const std::string saved = source.Save();
    ValleyWorld restored;
    RequireOk(restored.Load(saved.substr(std::string("version=1 ").size())));
    RequireEqual(restored.Save(), saved, "complete legacy format remains loadable");
    RequireError(restored.Load(ReplaceField(saved, "version", "2")), ErrorCode::Unsupported, "version");
    RequireError(restored.Load(ReplaceField(saved, "version", "broken")), ErrorCode::CorruptData, "version");
    RequireError(restored.Load(""), ErrorCode::CorruptData, "missing required field");
    RequireError(restored.Load("version=1"), ErrorCode::CorruptData, "missing required field");
    constexpr std::array<std::string_view, 8> keys{
        "zone", "weather", "time", "position", "yaw", "objectives", "inventory", "world"};
    for (auto key : keys) {
        std::string truncated = saved;
        const auto begin = truncated.find(std::string(key) + '=');
        const auto end = truncated.find(' ', begin);
        truncated.erase(begin, (end == std::string::npos ? truncated.size() : end + 1) - begin);
        RequireError(restored.Load(truncated), ErrorCode::CorruptData, "missing required field");
    }
    RequireEqual(restored.Save(), saved, "unsupported and incomplete loads are transactional");
}

HOLLOW_TEST(AshValleyWorld_SaveRejectsDuplicateFieldsAndInvalidFloats) {
    ValleyWorld world;
    Require(world.GiveItem(4), "preexisting item accepted");
    const std::string saved = world.Save();
    constexpr std::array<std::string_view, 9> duplicates{
        "version=1", "zone=0", "weather=0", "time=0", "position=0,0,0", "yaw=0",
        "objectives=00000", "inventory=00000000", "world=00000"};
    for (auto field : duplicates) {
        RequireError(world.Load(saved + ' ' + std::string(field)), ErrorCode::CorruptData, "duplicate");
    }
    constexpr std::array<std::string_view, 9> invalidPositions{
        "1,2,3junk", "nan,0,0", "0,inf,0", "0,0,-inf", "1,2,3,4", "1,2,",
        "10001,0,0", "0,-10001,0", "0,0,1e100"};
    for (auto value : invalidPositions) {
        RequireError(world.Load(ReplaceField(saved, "position", value)), ErrorCode::CorruptData, "position");
    }
    constexpr std::array<std::string_view, 6> invalidYaw{"nan", "inf", "0junk", "", "10001", "1e100"};
    for (auto value : invalidYaw) {
        RequireError(world.Load(ReplaceField(saved, "yaw", value)), ErrorCode::CorruptData, "yaw");
    }
    RequireError(world.Load(saved + " unexpected=1"), ErrorCode::Unsupported, "unknown field");
    RequireError(world.Load(std::string(16 * 1024 + 1, ' ')), ErrorCode::ResourceLimit, "size limit");
    RequireEqual(world.Save(), saved, "every malformed load preserves the previous state");
}

HOLLOW_TEST(AshValleyWorld_SaveUsesStableLocaleAndFullFloatPrecision) {
    ScopedCommaLocale locale;
    ValleyWorld world;
    const std::array<float, 3> position{1.23456776f, -0.765432119f, 16.123455f};
    constexpr float yaw = -0.123456791f;
    Require(world.SetPlayerPose(position, yaw), "precise pose accepted");
    const std::string saved = world.Save();
    ValleyWorld restored;
    RequireOk(restored.Load(saved));
    RequireEqual(restored.State().playerPosition, position, "all position bits survive the save");
    RequireEqual(restored.State().playerYaw, yaw, "all yaw bits survive the save");
    RequireEqual(restored.Save(), saved, "save text remains stable under a decimal-comma locale");
}

HOLLOW_TEST(AshValleyWorld_SaveFilesRoundTripAndReplaceExistingProgress) {
    SaveDirectory temporary;
    const auto path = temporary.path / u8"vall\u00e9e.sav";
    ValleyWorld source;
    Require(source.SetPlayerPose(ValleyWorld::InteractionPosition(0), 0.5f), "outpost pose accepted");
    Require(source.Interact(), "first objective completed");
    RequireOk(source.SaveToFile(path));
    ValleyWorld restored;
    RequireOk(restored.LoadFromFile(path));
    RequireEqual(restored.Save(), source.Save(), "disk save restores progression and pose");
    Require(source.SetPlayerPose(ValleyWorld::InteractionPosition(1), 1.0f), "creek pose accepted");
    Require(source.Interact(), "second objective completed");
    RequireOk(source.SaveToFile(path));
    RequireOk(restored.LoadFromFile(path));
    RequireEqual(restored.Save(), source.Save(), "existing save is replaced by new progress");
    std::size_t entries = 0;
    for (const auto& entry : std::filesystem::directory_iterator(temporary.path)) {
        RequireEqual(entry.path(), path, "temporary saves are cleaned up");
        ++entries;
    }
    RequireEqual(entries, std::size_t{1}, "only final save remains");
}

HOLLOW_TEST(AshValleyWorld_SaveFilesRejectCorruptionAndPreserveFailedReplacementTarget) {
    SaveDirectory temporary;
    ValleyWorld world;
    Require(world.GiveItem(3), "preexisting item accepted");
    const std::string before = world.Save();
    const auto corrupt = temporary.path / "corrupt.sav";
    {
        std::ofstream output(corrupt, std::ios::binary);
        output << "version=1 zone=4";
    }
    RequireError(world.LoadFromFile(corrupt), ErrorCode::CorruptData, "missing required field");
    RequireError(world.LoadFromFile(temporary.path / "missing.sav"), ErrorCode::NotFound, "save file");
    {
        std::ofstream output(corrupt, std::ios::binary | std::ios::trunc);
        output << std::string(16 * 1024 + 1, ' ');
    }
    RequireError(world.LoadFromFile(corrupt), ErrorCode::ResourceLimit, "size limit");
    RequireEqual(world.Save(), before, "failed disk loads preserve current progress");
    const auto blockedTarget = temporary.path / "existing-directory.sav";
    Require(std::filesystem::create_directory(blockedTarget), "create replacement blocker");
    {
        std::ofstream marker(blockedTarget / "keep.txt");
        marker << "existing content";
    }
    RequireError(world.SaveToFile(blockedTarget), ErrorCode::IoError, "replace");
    Require(std::filesystem::exists(blockedTarget / "keep.txt"), "failed replacement preserves the original target");
    for (const auto& entry : std::filesystem::directory_iterator(temporary.path)) {
        Require(entry.path().filename().string().find(".tmp.") == std::string::npos,
            "failed replacement removes its temporary file");
    }
}

int main(int argc, char** argv) {
    return RunAll("HollowAshValleyGameTests", argc, argv);
}
