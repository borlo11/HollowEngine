// CPU-only tests for the asset foundation: Result, asset paths, the resolver, the weak cache,
// image validation and CPU mip generation. Needs no GPU, window or Windows API.

#include "Engine/Assets/AssetCache.h"
#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/ImageData.h"
#include "Engine/Assets/MipChain.h"
#include "Engine/Core/Result.h"
#include "Engine/Core/Version.h"

#include "TestFiles.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

AssetPath MustParse(std::string_view text) {
    auto parsed = AssetPath::Parse(text);
    if (!parsed) {
        throw TestFailure("unexpected parse failure: " + parsed.GetError().Describe());
    }
    return parsed.Value();
}

std::uint8_t At(const MipChain& chain, std::size_t level, std::uint32_t x, std::uint32_t y,
        std::size_t channel) {
    const MipLevelInfo& info = chain.levels[level];
    return chain.pixels[info.offset + static_cast<std::size_t>(y) * info.rowPitch + x * 4 + channel];
}

ImageData Solid(std::uint32_t width, std::uint32_t height, std::array<std::uint8_t, 4> rgba) {
    ImageData image;
    image.width = width;
    image.height = height;
    image.pixels.resize(static_cast<std::size_t>(width) * height * 4);
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        std::copy(rgba.begin(), rgba.end(), image.pixels.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return image;
}

} // namespace

// ---------------------------------------------------------------- Result ---------------------

HOLLOW_TEST(Result_HoldsValueOrError) {
    Result<int> good = 42;
    Require(good.HasValue() && static_cast<bool>(good), "a value result reports success");
    RequireEqual(good.Value(), 42, "value");
    RequireEqual(good.ValueOr(7), 42, "ValueOr on success");
    RequireThrows<std::logic_error>([&] { (void)good.GetError(); },
        "GetError on a successful result is a programming error");

    Result<int> bad = MakeError(ErrorCode::NotFound, "missing");
    Require(!bad.HasValue() && !static_cast<bool>(bad), "an error result reports failure");
    RequireEqual(bad.GetError().code, ErrorCode::NotFound, "error code");
    RequireEqual(bad.GetError().Describe(), std::string("[NotFound] missing"), "error description");
    RequireEqual(bad.ValueOr(7), 7, "ValueOr on failure");
    RequireThrows<std::logic_error>([&] { (void)bad.Value(); },
        "Value on a failed result is a programming error");

    Result<std::string> text = std::string("hello");
    RequireEqual(std::move(text).Value(), std::string("hello"), "rvalue Value");
}

HOLLOW_TEST(Result_VoidSpecialization) {
    Result<void> good;
    Require(good.HasValue(), "default Result<void> is success");
    RequireThrows<std::logic_error>([&] { (void)good.GetError(); }, "GetError on success throws");
    Result<void> bad = MakeError(ErrorCode::IoError, "disk");
    Require(!bad.HasValue(), "error Result<void> is a failure");
    RequireEqual(bad.GetError().code, ErrorCode::IoError, "code");
}

HOLLOW_TEST(Result_EveryErrorCodeHasAName) {
    for (const ErrorCode code : {ErrorCode::InvalidArgument, ErrorCode::NotFound,
             ErrorCode::IoError, ErrorCode::Unsupported, ErrorCode::CorruptData,
             ErrorCode::OutOfRange, ErrorCode::ResourceLimit, ErrorCode::DeviceError,
             ErrorCode::Internal}) {
        Require(ToString(code) != "Unknown", "every ErrorCode has a name");
    }
}

// ---------------------------------------------------------------- Version --------------------

HOLLOW_TEST(Version_MatchesCMakeProjectVersion) {
    const std::string expected = std::to_string(HOLLOW_PROJECT_VERSION_MAJOR) + "."
        + (HOLLOW_PROJECT_VERSION_MINOR < 10 ? "0" : "")
        + std::to_string(HOLLOW_PROJECT_VERSION_MINOR);
    RequireEqual(std::string(kEngineVersion), expected, "Version.h must match the CMake project version");
    RequireEqual(kEngineMajor, HOLLOW_PROJECT_VERSION_MAJOR, "Version major must match CMake");
    RequireEqual(kEngineMinor, HOLLOW_PROJECT_VERSION_MINOR, "Version minor must match CMake");
}

// ---------------------------------------------------------------- AssetPath ------------------

HOLLOW_TEST(AssetPath_NormalizesSeparatorsDotsAndCase) {
    struct Case { const char* input; const char* display; const char* key; };
    const Case cases[] = {
        {"Textures/Brick.PNG", "Textures/Brick.PNG", "textures/brick.png"},
        {"textures\\Brick.png", "textures/Brick.png", "textures/brick.png"},
        {"./Textures//Brick.png", "Textures/Brick.png", "textures/brick.png"},
        {"Textures/./Sub/../Brick.png", "Textures/Brick.png", "textures/brick.png"},
        {"a/b/../../c.txt", "c.txt", "c.txt"},
        {"Models\\Props/Crate.OBJ", "Models/Props/Crate.OBJ", "models/props/crate.obj"},
        {"x.png", "x.png", "x.png"},
        {"dir/", "dir", "dir"},
    };
    for (const Case& c : cases) {
        const AssetPath path = MustParse(c.input);
        RequireEqual(path.Display(), std::string(c.display), std::string("display of ") + c.input);
        RequireEqual(path.Key(), std::string(c.key), std::string("key of ") + c.input);
    }
    Require(MustParse("Textures/A.png") == MustParse("textures\\.\\a.PNG"),
        "different spellings of one path compare equal");
    Require(!(MustParse("a.png") == MustParse("b.png")), "different paths are different");
}

HOLLOW_TEST(AssetPath_RejectsEscapingAbsoluteAndMalformedPaths) {
    const std::string tooLong(1025, 'a');
    const std::string embeddedNul(std::string("a") + '\0' + "b.png");
    const std::string newline("a\nb.png");
    const std::string inputs[] = {
        "", "/", "\\", "/etc/passwd", "\\\\server\\share\\x.png", "//server/x.png",
        "C:/Windows/x.png", "C:\\x.png", "textures/a.png:stream", "..", "../x.png",
        "a/../../x.png", "a/../..", ".", "./", "a/..", "trailingdot./x.png", "dir/file.",
        "dir/space /x.png", "bad<name>.png", "pipe|name.png", "star*.png", "what?.png",
        "quote\".png", tooLong, embeddedNul, newline,
    };
    for (const std::string& input : inputs) {
        auto parsed = AssetPath::Parse(input);
        Require(!parsed.HasValue(), "path must be rejected: '" + input.substr(0, 40) + "'");
        RequireEqual(parsed.GetError().code, ErrorCode::InvalidArgument, "rejection code");
        Require(parsed.GetError().message.find("Invalid asset path") != std::string::npos,
            "rejection message names the problem");
    }
}

HOLLOW_TEST(AssetPath_ExtensionDirectoryAndSibling) {
    RequireEqual(MustParse("Textures/Brick.PNG").Extension(), std::string(".png"), "extension");
    RequireEqual(MustParse("Textures/archive.tar.GZ").Extension(), std::string(".gz"), "last extension");
    RequireEqual(MustParse("Textures/noext").Extension(), std::string(), "no extension");
    RequireEqual(MustParse("Textures/.hidden").Extension(), std::string(), "dotfile has no extension");
    RequireEqual(MustParse("a.b/file").Extension(), std::string(), "dot in a directory name");
    RequireEqual(MustParse("Models/Props/Crate.obj").Directory(), std::string("Models/Props"), "directory");
    RequireEqual(MustParse("Crate.obj").Directory(), std::string(), "top-level directory");

    const AssetPath model = MustParse("Models/Props/Crate.obj");
    auto sibling = model.Sibling("crate.mtl");
    RequireEqual(RequireValue(sibling).Display(), std::string("Models/Props/crate.mtl"), "sibling file");
    auto up = model.Sibling("../Textures/wood.png");
    RequireEqual(RequireValue(up).Display(), std::string("Models/Textures/wood.png"), "sibling via ..");
    auto top = MustParse("crate.obj").Sibling("crate.mtl");
    RequireEqual(RequireValue(top).Display(), std::string("crate.mtl"), "sibling of a top-level file");

    RequireError(model.Sibling("../../../secret.txt"), ErrorCode::InvalidArgument, "escapes the asset root");
    RequireError(model.Sibling("/abs/x.png"), ErrorCode::InvalidArgument, "absolute");
    RequireError(model.Sibling("C:/x.png"), ErrorCode::InvalidArgument, "drive letters");
    RequireError(MustParse("crate.obj").Sibling("../x.png"), ErrorCode::InvalidArgument, "escapes");
}

HOLLOW_TEST(AssetPath_Utf8PathRoundTrip) {
    const std::string utf8 = "Textures/caf\xC3\xA9_\xE7\xB4\xA0.png"; // cafe-acute + CJK
    const std::filesystem::path path = PathFromUtf8(utf8);
    RequireEqual(PathToUtf8(path), utf8, "UTF-8 survives the round trip");
    auto parsed = AssetPath::Parse(utf8);
    Require(parsed.HasValue(), "non-ASCII file names are valid asset paths");
    RequireEqual(parsed.Value().Display(), utf8, "the display form keeps the original spelling");
    // Only ASCII letters are folded; the multi-byte characters must come through untouched.
    RequireEqual(parsed.Value().Key(), std::string("textures/caf\xC3\xA9_\xE7\xB4\xA0.png"),
        "non-ASCII characters are not case-folded");
}

// ---------------------------------------------------------------- AssetResolver --------------

HOLLOW_TEST(AssetResolver_RootValidation) {
    TempDirectory temp;
    RequireError(AssetResolver::Create({}), ErrorCode::InvalidArgument, "empty");
    RequireError(AssetResolver::Create(temp.Path() / "missing"), ErrorCode::NotFound, "does not exist");
    const auto file = temp.Write("not_a_directory.txt", "x");
    RequireError(AssetResolver::Create(file), ErrorCode::NotFound, "not a directory");
    auto resolver = AssetResolver::Create(temp.Path());
    Require(resolver.HasValue(), "an existing directory is a valid root");
    Require(resolver.Value().Root().is_absolute(), "the root is stored as an absolute path");
}

HOLLOW_TEST(AssetResolver_ResolvesExistingFilesAndReportsMissingOnes) {
    TempDirectory temp;
    temp.Write("Textures/Brick.png", "png");
    std::filesystem::create_directories(temp.Path() / "Textures" / "folder.png");
    auto created = AssetResolver::Create(temp.Path());
    const AssetResolver& resolver = RequireValue(created);

    auto found = resolver.ResolveFile(MustParse("Textures\\Brick.png"));
    Require(found.HasValue(), "existing file resolves");
    Require(std::filesystem::is_regular_file(found.Value()), "resolved path is a file");

    auto missing = resolver.ResolveFile(MustParse("Textures/nope.png"));
    RequireError(missing, ErrorCode::NotFound, "Textures/nope.png");
    Require(missing.GetError().message.find(PathToUtf8(resolver.Root())) != std::string::npos,
        "the error shows where the engine looked");

    RequireError(resolver.ResolveFile(MustParse("Textures/folder.png")), ErrorCode::InvalidArgument,
        "not a regular file");
}

HOLLOW_TEST(AssetResolver_IsIndependentOfTheWorkingDirectory) {
    TempDirectory assets;
    assets.Write("data.txt", "payload");
    TempDirectory elsewhere;
    auto created = AssetResolver::Create(assets.Path());
    const AssetResolver& resolver = RequireValue(created);

    const std::filesystem::path original = std::filesystem::current_path();
    std::filesystem::current_path(elsewhere.Path());
    struct Restore {
        std::filesystem::path path;
        ~Restore() { std::error_code ignored; std::filesystem::current_path(path, ignored); }
    } restore{original};

    auto text = resolver.ReadTextFile(MustParse("data.txt"), 1024);
    RequireEqual(RequireValue(text), std::string("payload"), "content read after changing directory");
    // A resolver created from a relative root made absolute at creation must also stay put.
    auto relative = AssetResolver::Create(std::filesystem::path("."));
    Require(relative.HasValue() && relative.Value().Root().is_absolute(), "relative root is made absolute");
    std::filesystem::current_path(assets.Path());
    RequireError(relative.Value().ResolveFile(MustParse("data.txt")), ErrorCode::NotFound,
        "data.txt"); // root was fixed to the old working directory
}

HOLLOW_TEST(AssetResolver_ReadTextFileLimitsAndErrors) {
    TempDirectory temp;
    temp.Write("small.txt", "0123456789");
    temp.Write("empty.txt", "");
    auto created = AssetResolver::Create(temp.Path());
    const AssetResolver& resolver = RequireValue(created);
    auto small = resolver.ReadTextFile(MustParse("small.txt"), 10);
    RequireEqual(RequireValue(small), std::string("0123456789"), "exact-limit read");
    RequireError(resolver.ReadTextFile(MustParse("small.txt"), 9), ErrorCode::ResourceLimit,
        "exceeds the 9 byte limit");
    auto empty = resolver.ReadTextFile(MustParse("empty.txt"), 10);
    RequireEqual(RequireValue(empty), std::string(), "empty file reads as empty text");
    RequireError(resolver.ReadTextFile(MustParse("nope.txt"), 10), ErrorCode::NotFound, "nope.txt");
}

HOLLOW_TEST(AssetResolver_FindsTheShippedAssets) {
    auto created = AssetResolver::Create(TestAssetsDirectory());
    const AssetResolver& resolver = RequireValue(created);
    for (const char* name : {"Textures/hollow_uvtest.png", "Textures/hollow_uvtest.bmp",
             "Textures/hollow_uvtest.jpg", "Textures/hollow_ground.png", "Textures/hollow_crate.png",
             "Textures/hollow_gray8.png", "Textures/hollow_gray16.png",
             "Textures/hollow_palette.png", "Textures/hollow_npot.png"}) {
        Require(resolver.ResolveFile(MustParse(name)).HasValue(), std::string("shipped asset ") + name);
    }
}

// ---------------------------------------------------------------- AssetCache -----------------

HOLLOW_TEST(AssetCache_SharesLiveAssetsAndForgetsReleasedOnes) {
    AssetCache<int> cache;
    Require(cache.Find("a") == nullptr, "unknown key is a miss");

    auto first = std::make_shared<const int>(11);
    cache.Store("a", first);
    auto second = cache.Find("a");
    Require(second == first, "a hit returns the same shared object");
    RequireEqual(cache.LiveCount(), std::size_t{1}, "one live entry");

    std::weak_ptr<const int> watcher = first;
    first.reset();
    Require(!watcher.expired(), "the cache holds weak references only; 'second' still owns it");
    second.reset();
    Require(watcher.expired(), "the cache must not keep an unreferenced asset alive");
    RequireEqual(cache.EntryCount(), std::size_t{1}, "the expired entry is still listed");
    RequireEqual(cache.LiveCount(), std::size_t{0}, "but is not live");
    Require(cache.Find("a") == nullptr, "an expired entry is a miss");
    RequireEqual(cache.EntryCount(), std::size_t{0}, "a miss erases the expired entry");
}

HOLLOW_TEST(AssetCache_PruneAndDistinctKeys) {
    AssetCache<std::string> cache;
    auto kept = std::make_shared<const std::string>("kept");
    {
        auto temporary = std::make_shared<const std::string>("temporary");
        cache.Store("kept|srgb", kept);
        cache.Store("kept|linear", std::make_shared<const std::string>("variant"));
        cache.Store("temp", temporary);
    }
    RequireEqual(cache.EntryCount(), std::size_t{3}, "three entries stored");
    RequireEqual(cache.Prune(), std::size_t{2}, "two entries had expired");
    RequireEqual(cache.EntryCount(), std::size_t{1}, "one entry remains");
    Require(cache.Find("kept|srgb") == kept, "the live entry survives pruning");
    Require(cache.Find("kept|linear") == nullptr, "options are part of the key: other variant is unrelated");
}

// ---------------------------------------------------------------- Image validation -----------

HOLLOW_TEST(ImageData_ValidatesDimensionsAndOverflow) {
    auto ok = ValidateImageSize(64, 32);
    RequireEqual(RequireValue(ok), std::size_t{64 * 32 * 4}, "RGBA8 byte size");
    RequireError(ValidateImageSize(0, 10), ErrorCode::InvalidArgument, "nonzero");
    RequireError(ValidateImageSize(10, 0), ErrorCode::InvalidArgument, "nonzero");
    RequireError(ValidateImageSize(kMaxImageDimension + 1, 1), ErrorCode::ResourceLimit, "per edge");
    RequireError(ValidateImageSize(1, kMaxImageDimension + 1), ErrorCode::ResourceLimit, "per edge");
    RequireError(ValidateImageSize(std::numeric_limits<std::uint32_t>::max(),
        std::numeric_limits<std::uint32_t>::max()), ErrorCode::ResourceLimit, "per edge");
    // 16384 x 16384 passes the edge limit but would be 1 GiB of pixels.
    RequireError(ValidateImageSize(16384, 16384), ErrorCode::ResourceLimit, "more than");
    // The largest allowed images: exactly at the pixel cap.
    Require(ValidateImageSize(8192, 8192).HasValue(), "8192 x 8192 is the largest square image");
    Require(ValidateImageSize(16384, 4096).HasValue(), "16384 x 4096 is allowed");
    RequireError(ValidateImageSize(16384, 4097), ErrorCode::ResourceLimit, "more than");
}

HOLLOW_TEST(ImageData_ValidatesBufferLength) {
    Require(MakeImage(2, 2, std::vector<std::uint8_t>(16)).HasValue(), "exact buffer is valid");
    RequireError(MakeImage(2, 2, std::vector<std::uint8_t>(15)), ErrorCode::InvalidArgument, "holds 15 bytes");
    RequireError(MakeImage(2, 2, std::vector<std::uint8_t>(17)), ErrorCode::InvalidArgument, "holds 17 bytes");
    RequireError(MakeImage(0, 2, {}), ErrorCode::InvalidArgument, "nonzero");
    ImageData stride;
    stride.width = 3;
    stride.height = 1;
    stride.pixels.resize(12);
    RequireEqual(stride.RowPitch(), std::size_t{12}, "row pitch is width * 4 with no padding");
    RequireOk(ValidateImage(stride));
}

// ---------------------------------------------------------------- sRGB / mip chains ----------

HOLLOW_TEST(Srgb_TransferFunctionsAreInverseAndClamped) {
    RequireNear(SrgbToLinear(0.0f), 0.0, 1e-9, "black");
    RequireNear(SrgbToLinear(1.0f), 1.0, 1e-9, "white");
    RequireNear(SrgbToLinear(0.5f), 0.21404114, 1e-6, "mid gray decodes to 21.4% linear");
    RequireNear(SrgbToLinear(0.04045f), 0.04045 / 12.92, 1e-7, "linear segment boundary");
    RequireNear(LinearToSrgb(0.5f), 0.7353569, 1e-6, "50% linear encodes to 73.5%");
    // The two segments of the standard differ by under 2e-6 at the threshold; below it the
    // linear segment (x * 12.92) applies.
    RequireNear(LinearToSrgb(0.0031308f), 0.0031308 * 12.92, 1e-7, "linear segment boundary");
    RequireNear(LinearToSrgb(0.0031308f), 0.04044823, 3e-6, "segments agree at the boundary");
    for (int code = 0; code < 256; ++code) {
        const float encoded = static_cast<float>(code) / 255.0f;
        RequireNear(LinearToSrgb(SrgbToLinear(encoded)), encoded, 2e-6, "round trip of code " + std::to_string(code));
    }
    RequireNear(SrgbToLinear(-1.0f), 0.0, 0.0, "negative input clamps to 0");
    RequireNear(SrgbToLinear(2.0f), 1.0, 0.0, "values above 1 clamp to 1");
    RequireNear(LinearToSrgb(std::numeric_limits<float>::quiet_NaN()), 0.0, 0.0, "NaN maps to 0");
    RequireNear(SrgbToLinear(std::numeric_limits<float>::infinity()), 1.0, 0.0, "infinity clamps to 1");
}

HOLLOW_TEST(MipChain_LevelCountMatchesDirect3DConvention) {
    RequireEqual(MipLevelCount(1, 1), 1u, "1x1");
    RequireEqual(MipLevelCount(2, 2), 2u, "2x2");
    RequireEqual(MipLevelCount(3, 3), 2u, "3x3");
    RequireEqual(MipLevelCount(4, 4), 3u, "4x4");
    RequireEqual(MipLevelCount(64, 64), 7u, "64x64");
    RequireEqual(MipLevelCount(37, 21), 6u, "37x21 is limited by its larger edge");
    RequireEqual(MipLevelCount(16384, 1), 15u, "16384x1");
    RequireEqual(MipLevelCount(0, 0), 0u, "empty");
}

HOLLOW_TEST(MipChain_LayoutOffsetsAndSizes) {
    const ImageData image = Solid(37, 21, {10, 20, 30, 255});
    auto built = BuildMipChain(image, ColorSpace::Linear, true);
    const MipChain& chain = RequireValue(built);
    RequireEqual(chain.levels.size(), std::size_t{6}, "level count");
    const std::uint32_t expectedWidth[] = {37, 18, 9, 4, 2, 1};
    const std::uint32_t expectedHeight[] = {21, 10, 5, 2, 1, 1};
    std::size_t offset = 0;
    for (std::size_t level = 0; level < chain.levels.size(); ++level) {
        RequireEqual(chain.levels[level].width, expectedWidth[level], "width of level " + std::to_string(level));
        RequireEqual(chain.levels[level].height, expectedHeight[level], "height of level " + std::to_string(level));
        RequireEqual(chain.levels[level].rowPitch, std::size_t{expectedWidth[level]} * 4, "pitch");
        RequireEqual(chain.levels[level].offset, offset, "offset of level " + std::to_string(level));
        offset += chain.levels[level].rowPitch * expectedHeight[level];
    }
    RequireEqual(chain.pixels.size(), offset, "total byte size");
    Require(std::equal(image.pixels.begin(), image.pixels.end(), chain.pixels.begin()),
        "level 0 is a copy of the source image");
}

HOLLOW_TEST(MipChain_ConstantImagesStayConstantForAnySize) {
    for (const ColorSpace space : {ColorSpace::Srgb, ColorSpace::Linear}) {
        for (const auto& size : std::vector<std::array<std::uint32_t, 2>>{
                 {1, 1}, {2, 2}, {3, 3}, {5, 3}, {7, 13}, {64, 1}, {1, 33}, {37, 21}, {100, 100}}) {
            const ImageData image = Solid(size[0], size[1], {200, 100, 50, 77});
            auto built = BuildMipChain(image, space, true);
            const MipChain& chain = RequireValue(built);
            for (std::size_t level = 0; level < chain.levels.size(); ++level) {
                const MipLevelInfo& info = chain.levels[level];
                for (std::uint32_t y = 0; y < info.height; ++y) {
                    for (std::uint32_t x = 0; x < info.width; ++x) {
                        Require(At(chain, level, x, y, 0) == 200 && At(chain, level, x, y, 1) == 100
                                && At(chain, level, x, y, 2) == 50 && At(chain, level, x, y, 3) == 77,
                            "constant image changed in level " + std::to_string(level) + " of "
                                + std::to_string(size[0]) + "x" + std::to_string(size[1]));
                    }
                }
            }
        }
    }
}

HOLLOW_TEST(MipChain_LinearSpaceAveragesBytesExactly) {
    ImageData image;
    image.width = 2;
    image.height = 2;
    image.pixels = {0, 0, 0, 255,   100, 0, 0, 255,
                    0, 200, 0, 255, 100, 200, 4, 255};
    auto built = BuildMipChain(image, ColorSpace::Linear, true);
    const MipChain& chain = RequireValue(built);
    RequireEqual(chain.levels.size(), std::size_t{2}, "levels");
    RequireEqual(int{At(chain, 1, 0, 0, 0)}, 50, "red average");
    RequireEqual(int{At(chain, 1, 0, 0, 1)}, 100, "green average");
    RequireEqual(int{At(chain, 1, 0, 0, 2)}, 1, "blue average (1.0 rounds to 1)");
    RequireEqual(int{At(chain, 1, 0, 0, 3)}, 255, "alpha average");
}

HOLLOW_TEST(MipChain_SrgbColorsAreAveragedInLinearLight) {
    ImageData image;
    image.width = 2;
    image.height = 1;
    image.pixels = {0, 0, 0, 0,   255, 255, 255, 255};
    auto built = BuildMipChain(image, ColorSpace::Srgb, true);
    const MipChain& chain = RequireValue(built);
    // Mean of 0.0 and 1.0 linear light is 0.5, which is sRGB 0.7354 = code 188 (not 128).
    RequireEqual(int{At(chain, 1, 0, 0, 0)}, 188, "red encodes the linear mean");
    RequireEqual(int{At(chain, 1, 0, 0, 1)}, 188, "green encodes the linear mean");
    RequireEqual(int{At(chain, 1, 0, 0, 2)}, 188, "blue encodes the linear mean");
    RequireEqual(int{At(chain, 1, 0, 0, 3)}, 128, "alpha is always averaged linearly (127.5 rounds up)");
}

HOLLOW_TEST(MipChain_OddSizesUseAreaWeights) {
    // 3x1 -> 1x1: all three texels contribute 1/3 each.
    ImageData three;
    three.width = 3;
    three.height = 1;
    three.pixels = {30, 0, 0, 255,   60, 0, 0, 255,   90, 0, 0, 255};
    auto builtThree = BuildMipChain(three, ColorSpace::Linear, true);
    RequireEqual(int{At(RequireValue(builtThree), 1, 0, 0, 0)}, 60, "mean of 30, 60 and 90");

    // 5x1 -> 2x1: texels split 2.5 / 2.5 with the middle texel shared half-and-half.
    ImageData five;
    five.width = 5;
    five.height = 1;
    five.pixels = {0, 0, 0, 255,   0, 0, 0, 255,   100, 0, 0, 255,   200, 0, 0, 255,   200, 0, 0, 255};
    auto builtFive = BuildMipChain(five, ColorSpace::Linear, true);
    const MipChain& chain = RequireValue(builtFive);
    RequireEqual(chain.levels[1].width, 2u, "5 -> 2");
    // left = (0 + 0 + 0.5 * 100) / 2.5 = 20; right = (0.5 * 100 + 200 + 200) / 2.5 = 180.
    RequireEqual(int{At(chain, 1, 0, 0, 0)}, 20, "left texel");
    RequireEqual(int{At(chain, 1, 1, 0, 0)}, 180, "right texel");
}

HOLLOW_TEST(MipChain_OptionsAndFailures) {
    const ImageData image = Solid(8, 8, {1, 2, 3, 4});
    auto single = BuildMipChain(image, ColorSpace::Srgb, false);
    RequireEqual(RequireValue(single).levels.size(), std::size_t{1}, "generateMips == false keeps one level");

    auto first = BuildMipChain(image, ColorSpace::Srgb, true);
    auto second = BuildMipChain(image, ColorSpace::Srgb, true);
    Require(RequireValue(first).pixels == RequireValue(second).pixels, "mip generation is deterministic");

    ImageData broken = image;
    broken.pixels.pop_back();
    RequireError(BuildMipChain(broken, ColorSpace::Srgb, true), ErrorCode::InvalidArgument, "holds");
    RequireError(BuildMipChain(ImageData{}, ColorSpace::Srgb, true), ErrorCode::InvalidArgument, "nonzero");
}

HOLLOW_TEST(MipChain_ChessboardMinifiesToLinearGray) {
    // A 1-pixel black/white chessboard has a linear mean of 0.5 at every mip level >= 1,
    // which is sRGB code 188 - the value a GPU must reproduce in the texture tests.
    ImageData board;
    board.width = 16;
    board.height = 16;
    board.pixels.resize(16 * 16 * 4);
    for (std::uint32_t y = 0; y < 16; ++y) {
        for (std::uint32_t x = 0; x < 16; ++x) {
            const std::uint8_t value = ((x + y) % 2 == 0) ? 255 : 0;
            std::uint8_t* pixel = &board.pixels[(static_cast<std::size_t>(y) * 16 + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = value;
            pixel[3] = 255;
        }
    }
    auto built = BuildMipChain(board, ColorSpace::Srgb, true);
    const MipChain& chain = RequireValue(built);
    RequireEqual(chain.levels.size(), std::size_t{5}, "16x16 has five levels");
    for (std::size_t level = 1; level < chain.levels.size(); ++level) {
        for (std::uint32_t y = 0; y < chain.levels[level].height; ++y) {
            for (std::uint32_t x = 0; x < chain.levels[level].width; ++x) {
                RequireEqual(int{At(chain, level, x, y, 1)}, 188, "linear-light mean at level " + std::to_string(level));
            }
        }
    }
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowAssetTests", argc, argv);
}
