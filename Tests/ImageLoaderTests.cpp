// Tests of the WIC image loader. No GPU or window is involved: files are decoded to RGBA8 on the
// CPU and compared with the exactly known pixels of the shipped fixtures (see
// Tools/generate_assets.py for their definition).

#include "Engine/Assets/AssetLocator.h"
#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/ImageData.h"
#include "Engine/Assets/ImageLoader.h"

#include "TestFiles.h"
#include "TestSupport.h"

#include <windows.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

using Pixel = std::array<int, 4>;

Pixel At(const ImageData& image, std::uint32_t x, std::uint32_t y) {
    Require(x < image.width && y < image.height, "pixel lies inside the image");
    const std::size_t offset = static_cast<std::size_t>(y) * image.RowPitch() + static_cast<std::size_t>(x) * 4;
    return {image.pixels[offset], image.pixels[offset + 1], image.pixels[offset + 2], image.pixels[offset + 3]};
}

void RequirePixel(const ImageData& image, std::uint32_t x, std::uint32_t y, Pixel expected,
        int tolerance, const std::string& what) {
    const Pixel actual = At(image, x, y);
    for (std::size_t channel = 0; channel < 4; ++channel) {
        if (std::abs(actual[channel] - expected[channel]) > tolerance) {
            throw TestFailure(what + ": pixel (" + std::to_string(x) + "," + std::to_string(y)
                + ") is (" + std::to_string(actual[0]) + "," + std::to_string(actual[1]) + ","
                + std::to_string(actual[2]) + "," + std::to_string(actual[3]) + "), expected ("
                + std::to_string(expected[0]) + "," + std::to_string(expected[1]) + ","
                + std::to_string(expected[2]) + "," + std::to_string(expected[3]) + ") +/- "
                + std::to_string(tolerance));
        }
    }
}

std::filesystem::path Asset(const char* relative) {
    return TestAssetsDirectory() / relative;
}

ImageData Load(const char* relative) {
    auto loaded = LoadImageFile(Asset(relative));
    return RequireValue(loaded);
}

// The shared quadrant layout of hollow_uvtest.{png,bmp,jpg}.
void RequireUvTestLayout(const ImageData& image, int tolerance, const std::string& what) {
    RequireEqual(image.width, 64u, what + " width");
    RequireEqual(image.height, 64u, what + " height");
    RequireEqual(image.pixels.size(), std::size_t{64 * 64 * 4}, what + " buffer size");
    RequirePixel(image, 24, 24, {255, 0, 0, 255}, tolerance, what + " top-left is red");
    RequirePixel(image, 56, 24, {0, 255, 0, 255}, tolerance, what + " top-right is green");
    RequirePixel(image, 24, 56, {0, 0, 255, 255}, tolerance, what + " bottom-left is blue");
    RequirePixel(image, 44, 44, {255, 255, 0, 255}, tolerance, what + " bottom-right is yellow");
    RequirePixel(image, 8, 8, {255, 255, 255, 255}, tolerance, what + " marker is white");
}

std::uint32_t ReferenceCrc32(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

void AppendBigEndian(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
    }
}

void AppendChunk(std::vector<std::uint8_t>& png, const char* type, const std::vector<std::uint8_t>& data) {
    AppendBigEndian(png, static_cast<std::uint32_t>(data.size()));
    std::vector<std::uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    png.insert(png.end(), body.begin(), body.end());
    AppendBigEndian(png, ReferenceCrc32(body));
}

// A structurally complete PNG (IHDR, IDAT, IEND, all checksums right) that declares the given size
// but carries only an empty zlib stream as pixel data. It passes the container check, so it is
// the decoder and the size validation that have to refuse an absurd or zero size.
std::vector<std::uint8_t> PngDeclaring(std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<std::uint8_t> header;
    AppendBigEndian(header, width);
    AppendBigEndian(header, height);
    header.insert(header.end(), {8, 6, 0, 0, 0}); // 8-bit RGBA, no interlace
    AppendChunk(png, "IHDR", header);
    AppendChunk(png, "IDAT", {0x78, 0x9C, 0x03, 0x00, 0x00, 0x00, 0x00, 0x01}); // zlib stream of no data
    AppendChunk(png, "IEND", {});
    return png;
}

std::string AsText(const std::vector<std::uint8_t>& bytes) {
    return std::string(bytes.begin(), bytes.end());
}

std::vector<std::uint8_t> Prefix(const std::vector<std::uint8_t>& bytes, std::size_t count) {
    return std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(count, bytes.size())));
}

bool IsRejection(ErrorCode code) {
    return code == ErrorCode::CorruptData || code == ErrorCode::Unsupported;
}

} // namespace

HOLLOW_TEST(Png_DecodesExactPixelsAlphaAndOrientation) {
    const ImageData image = Load("Textures/hollow_uvtest.png");
    RequireUvTestLayout(image, 0, "PNG");
    RequirePixel(image, 60, 60, {255, 255, 0, 128}, 0, "straight (non-premultiplied) alpha is preserved");
    RequirePixel(image, 0, 63, {0, 0, 255, 255}, 0, "last row starts at the bottom-left corner");
    RequirePixel(image, 63, 0, {0, 255, 0, 255}, 0, "first row ends at the top-right corner");
    RequirePixel(image, 3, 3, {255, 0, 0, 255}, 0, "marker margin");
    RequirePixel(image, 12, 12, {255, 0, 0, 255}, 0, "marker margin on the far side");
}

HOLLOW_TEST(Bmp_DecodesExactPixels) {
    const ImageData image = Load("Textures/hollow_uvtest.bmp");
    RequireUvTestLayout(image, 0, "BMP");
    RequirePixel(image, 60, 60, {255, 255, 0, 255}, 0, "a 24-bit BMP has no alpha: opaque");
}

HOLLOW_TEST(Jpeg_DecodesWithinCompressionTolerance) {
    const ImageData image = Load("Textures/hollow_uvtest.jpg");
    RequireUvTestLayout(image, 10, "JPEG");
    RequirePixel(image, 60, 60, {255, 255, 0, 255}, 10, "JPEG has no alpha: opaque");
}

HOLLOW_TEST(Decoder_ConvertsGrayscalePaletteAndSixteenBitSources) {
    const ImageData gray8 = Load("Textures/hollow_gray8.png");
    RequireEqual(gray8.width, 16u, "gray8 width");
    for (std::uint32_t x = 0; x < 16; ++x) {
        const int value = static_cast<int>(16 * x);
        RequirePixel(gray8, x, 5, {value, value, value, 255}, 0, "8-bit gray column " + std::to_string(x));
    }

    const ImageData gray16 = Load("Textures/hollow_gray16.png");
    for (std::uint32_t x = 0; x < 16; ++x) {
        const int value = static_cast<int>(16 * x); // 4096 * x / 256, within WIC's rounding choice
        RequirePixel(gray16, x, 9, {value, value, value, 255}, 2, "16-bit gray column " + std::to_string(x));
    }

    const ImageData palette = Load("Textures/hollow_palette.png");
    RequirePixel(palette, 3, 3, {255, 0, 0, 255}, 0, "palette entry 0 (top-left)");
    RequirePixel(palette, 12, 3, {0, 255, 0, 255}, 0, "palette entry 1 (top-right)");
    RequirePixel(palette, 3, 12, {0, 0, 255, 255}, 0, "palette entry 2 (bottom-left)");
    RequirePixel(palette, 12, 12, {255, 255, 255, 255}, 0, "palette entry 3 (bottom-right)");
}

HOLLOW_TEST(Decoder_HandlesNonPowerOfTwoSizesWithoutStrideErrors) {
    const ImageData image = Load("Textures/hollow_npot.png");
    RequireEqual(image.width, 37u, "width");
    RequireEqual(image.height, 21u, "height");
    RequireEqual(image.RowPitch(), std::size_t{37 * 4}, "rows are tightly packed");
    RequireEqual(image.pixels.size(), std::size_t{37 * 21 * 4}, "buffer size");
    for (std::uint32_t y = 0; y < 21; ++y) {
        for (std::uint32_t x = 0; x < 37; ++x) {
            // Same integer rule as Tools/generate_assets.py (rounded half up).
            const int red = static_cast<int>((255 * x + 18) / 36);
            const int green = static_cast<int>((255 * y + 10) / 20);
            RequirePixel(image, x, y, {red, green, 64, 255}, 0, "gradient");
        }
    }
}

HOLLOW_TEST(Decoder_MemoryDecodeMatchesFileDecode) {
    const auto bytes = ReadAllBytes(Asset("Textures/hollow_uvtest.png"));
    auto fromMemory = DecodeImageMemory(bytes, "memory:uvtest");
    const ImageData& memoryImage = RequireValue(fromMemory);
    const ImageData fileImage = Load("Textures/hollow_uvtest.png");
    Require(memoryImage.width == fileImage.width && memoryImage.height == fileImage.height, "same size");
    Require(memoryImage.pixels == fileImage.pixels, "same pixels");
    RequireError(DecodeImageMemory({}, "memory:empty"), ErrorCode::CorruptData, "memory:empty");
}

HOLLOW_TEST(Decoder_TrustsContentNotTheFileExtension) {
    TempDirectory temp;
    const auto png = ReadAllBytes(Asset("Textures/hollow_uvtest.png"));
    const auto jpg = ReadAllBytes(Asset("Textures/hollow_uvtest.jpg"));
    const auto bmp = ReadAllBytes(Asset("Textures/hollow_uvtest.bmp"));
    const auto asJpg = temp.Write("png_named.jpg", AsText(png));
    const auto asPng = temp.Write("jpeg_named.png", AsText(jpg));
    const auto asTxt = temp.Write("bmp_named.dat", AsText(bmp));
    for (const auto& path : {asJpg, asPng, asTxt}) {
        auto loaded = LoadImageFile(path);
        RequireUvTestLayout(RequireValue(loaded), 10, path.filename().string());
    }
}

HOLLOW_TEST(Decoder_ReportsMissingFilesAndNonFiles) {
    TempDirectory temp;
    const auto missing = temp.Path() / "does_not_exist.png";
    auto result = LoadImageFile(missing);
    RequireError(result, ErrorCode::NotFound, "does_not_exist.png");
    Require(result.GetError().message.find("Cannot load image") != std::string::npos, "message says what failed");
    RequireError(LoadImageFile(temp.Path()), ErrorCode::InvalidArgument, "not a regular file");
}

HOLLOW_TEST(Decoder_RejectsEmptyGarbageAndWrongFormatFiles) {
    TempDirectory temp;
    const auto empty = temp.Write("empty.png", "");
    const auto text = temp.Write("text.png", "this is not an image, just text\n");
    std::string noise(4096, '\0');
    for (std::size_t i = 0; i < noise.size(); ++i) {
        noise[i] = static_cast<char>((i * 131 + 7) % 251);
    }
    const auto random = temp.Write("noise.jpg", noise);
    for (const auto& path : {empty, text, random}) {
        auto result = LoadImageFile(path);
        Require(!result.HasValue(), path.filename().string() + " must be rejected");
        Require(IsRejection(result.GetError().code), path.filename().string() + ": " + result.GetError().Describe());
        Require(result.GetError().message.find(path.filename().string()) != std::string::npos,
            "the message names the file: " + result.GetError().message);
    }
}

namespace {

// Truncation points: fractions of the file, positions near both ends (the last chunk of a PNG, the
// end-of-image marker of a JPEG, the last pixel row of a BMP) and the tiny header-only prefixes.
std::vector<std::size_t> TruncationPoints(std::size_t size) {
    std::vector<std::size_t> points{1, 20, 64, 100};
    for (const std::size_t eighths : {1u, 2u, 3u, 4u, 5u, 6u, 7u}) {
        points.push_back(size * eighths / 8);
    }
    for (const std::size_t back : {1u, 2u, 3u, 4u, 8u, 12u, 13u, 16u, 100u}) {
        if (size > back) {
            points.push_back(size - back);
        }
    }
    std::sort(points.begin(), points.end());
    points.erase(std::unique(points.begin(), points.end()), points.end());
    points.erase(std::remove_if(points.begin(), points.end(), [size](std::size_t p) { return p >= size; }), points.end());
    return points;
}

} // namespace

// WIC on Windows 11 decodes a PNG cut anywhere after its header, and a JPEG cut after its first
// scan lines, into a partly black/grey image *without an error* (measured, see ImageContainer.h).
// Every truncated file must nevertheless be rejected, and for PNG and JPEG the verdict must come
// from the container check - the decoder cannot be relied on, so the message has to say "truncated".
HOLLOW_TEST(Decoder_RejectsTruncatedFiles) {
    TempDirectory temp;
    struct Source { const char* asset; const char* extension; bool checkedByContainer; };
    const Source sources[] = {
        {"Textures/hollow_ground.png", "png", true},
        {"Textures/hollow_uvtest.png", "png", true},
        {"Textures/hollow_uvtest.jpg", "jpg", true},
        {"Textures/hollow_uvtest.bmp", "bmp", false},
    };
    std::size_t cases = 0;
    for (const Source& source : sources) {
        const auto bytes = ReadAllBytes(Asset(source.asset));
        for (const std::size_t length : TruncationPoints(bytes.size())) {
            const std::string what = std::string(source.asset) + " cut to " + std::to_string(length) + " of "
                + std::to_string(bytes.size()) + " bytes";
            const auto path = temp.Write(std::string("cut.") + source.extension, AsText(Prefix(bytes, length)));

            auto fromFile = LoadImageFile(path);
            Require(!fromFile.HasValue(), what + " must be rejected");
            Require(IsRejection(fromFile.GetError().code), what + ": " + fromFile.GetError().Describe());
            Require(fromFile.GetError().message.find("cut." + std::string(source.extension)) != std::string::npos,
                what + ": the message names the file: " + fromFile.GetError().message);
            // Below eight bytes the data is not recognizable as PNG or JPEG yet, so only WIC can judge it.
            if (source.checkedByContainer && length >= 8) {
                Require(fromFile.GetError().message.find("truncated") != std::string::npos,
                    what + ": the container check should report the truncation: " + fromFile.GetError().message);
            }

            auto fromMemory = DecodeImageMemory(Prefix(bytes, length), "memory:cut");
            Require(!fromMemory.HasValue(), what + " must be rejected when decoded from memory too");
            RequireEqual(fromMemory.GetError().code, fromFile.GetError().code, what + ": same error code from file and memory");
            ++cases;
        }
    }
    Require(cases > 50, "a meaningful number of truncations was tried (" + std::to_string(cases) + ")");
}

// WIC does not verify PNG checksums or the compressed stream either (a flipped byte inside IDAT
// decodes to noise); the container check does verify the CRC of every critical chunk.
HOLLOW_TEST(Decoder_RejectsDamagedPngData) {
    TempDirectory temp;
    const auto png = ReadAllBytes(Asset("Textures/hollow_ground.png"));
    for (const std::size_t percent : {20u, 35u, 50u, 65u, 80u, 95u}) {
        auto damaged = png;
        const std::size_t at = damaged.size() * percent / 100;
        damaged[at] = static_cast<std::uint8_t>(damaged[at] ^ 0x5Au);
        const auto path = temp.Write("damaged.png", AsText(damaged));
        auto result = LoadImageFile(path);
        Require(!result.HasValue(), "a flipped byte at " + std::to_string(percent) + "% must be rejected");
        RequireEqual(result.GetError().code, ErrorCode::CorruptData, "error code");
        Require(result.GetError().message.find("CRC-32") != std::string::npos,
            "the message names the failed checksum: " + result.GetError().message);
    }
}

HOLLOW_TEST(Decoder_IgnoresBytesAfterTheEndOfTheImage) {
    TempDirectory temp;
    const char* assets[] = {"Textures/hollow_uvtest.png", "Textures/hollow_uvtest.jpg", "Textures/hollow_uvtest.bmp"};
    for (const char* asset : assets) {
        const ImageData original = Load(asset);
        auto padded = ReadAllBytes(Asset(asset));
        padded.insert(padded.end(), {0, 0, 0, 0, 1, 2, 3, 4, 0xFF, 0xD9, 'I', 'E', 'N', 'D'});
        const auto path = temp.Write(std::string("padded") + std::filesystem::path(asset).extension().string(), AsText(padded));
        auto loaded = LoadImageFile(path);
        const ImageData& image = RequireValue(loaded);
        Require(image.width == original.width && image.height == original.height && image.pixels == original.pixels,
            std::string(asset) + " with trailing bytes decodes to the same pixels");
    }
}

HOLLOW_TEST(Decoder_RejectsAnOversizedFileWithoutReadingIt) {
    TempDirectory temp;
    const auto path = temp.Path() / "huge.png";
    {
        std::ofstream create(path, std::ios::binary);
        Require(create.good(), "the temporary file can be created");
    }
    std::error_code error;
    std::filesystem::resize_file(path, kMaxEncodedImageBytes + 1, error); // sparse: no data is written
    Require(!error, "the temporary file can be extended: " + error.message());
    auto result = LoadImageFile(path);
    RequireError(result, ErrorCode::ResourceLimit, "huge.png");
    Require(result.GetError().message.find("byte limit") != std::string::npos, "message states the limit: " + result.GetError().message);
}

HOLLOW_TEST(Decoder_RejectsContainersOtherThanPngJpegBmp) {
    auto result = DecodeImageMemory(kTinyGif, "memory:tiny.gif");
    RequireError(result, ErrorCode::Unsupported, "memory:tiny.gif");
}

HOLLOW_TEST(Decoder_RejectsAbsurdDeclaredSizes) {
    // 40000 x 40000 would need 6.4 GB. Whether WIC refuses the header itself or the loader's
    // size validation does, the result must be a clean error and never an allocation attempt.
    auto huge = DecodeImageMemory(PngDeclaring(40000, 40000), "memory:huge.png");
    Require(!huge.HasValue(), "an absurd declared size must be rejected");
    Require(huge.GetError().message.find("memory:huge.png") != std::string::npos, "message names the source");

    auto zero = DecodeImageMemory(PngDeclaring(0, 16), "memory:zero.png");
    Require(!zero.HasValue(), "a zero-width PNG must be rejected");
}

HOLLOW_TEST(Decoder_InitializesAndBalancesComOnEveryThreadModel) {
    const auto path = Asset("Textures/hollow_uvtest.png");
    // 1. A thread without COM: the loader initializes COM and must leave it uninitialized.
    HRESULT afterFresh = E_FAIL;
    bool freshOk = false;
    std::thread([&] {
        freshOk = LoadImageFile(path).HasValue();
        afterFresh = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(afterFresh)) {
            CoUninitialize();
        }
    }).join();
    Require(freshOk, "load on a thread without COM");
    RequireEqual(afterFresh, S_OK, "the loader left COM balanced (first init after the load returns S_OK)");

    // 2. A thread already in a single-threaded apartment (what SDL sets up): must not fail, and
    //    must not disturb the apartment's reference count.
    HRESULT afterSta = E_FAIL;
    bool staOk = false;
    std::thread([&] {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        staOk = SUCCEEDED(init) && LoadImageFile(path).HasValue();
        CoUninitialize();
        afterSta = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(afterSta)) {
            CoUninitialize();
        }
    }).join();
    Require(staOk, "load on a thread that already runs an STA");
    RequireEqual(afterSta, S_OK, "the STA's single init was released by a single CoUninitialize");

    // 3. A thread already in the multithreaded apartment.
    bool mtaOk = false;
    std::thread([&] {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        mtaOk = SUCCEEDED(init) && LoadImageFile(path).HasValue();
        CoUninitialize();
    }).join();
    Require(mtaOk, "load on a thread that already runs an MTA");
}

HOLLOW_TEST(Decoder_RepeatedLoadsAreStable) {
    const auto path = Asset("Textures/hollow_ground.png");
    for (int i = 0; i < 100; ++i) {
        auto loaded = LoadImageFile(path);
        Require(loaded.HasValue() && loaded.Value().width == 128 && loaded.Value().height == 128,
            "load #" + std::to_string(i));
    }
}

HOLLOW_TEST(AssetLocator_FindsAssetsNextToTheExecutableFromAnyWorkingDirectory) {
    TempDirectory elsewhere;
    const std::filesystem::path original = std::filesystem::current_path();
    std::filesystem::current_path(elsewhere.Path());
    struct Restore {
        std::filesystem::path path;
        ~Restore() { std::error_code ignored; std::filesystem::current_path(path, ignored); }
    } restore{original};

    auto resolver = LocateAssetRoot();
    Require(resolver.HasValue(), "the Assets folder is copied next to the executable: "
        + (resolver.HasValue() ? std::string() : resolver.GetError().Describe()));
    auto texture = resolver.Value().ResolveFile(AssetPath::Parse("textures\\HOLLOW_UVTEST.PNG").Value());
    Require(texture.HasValue(), "an asset resolves independently of the working directory");
    auto decoded = LoadImageFile(texture.Value());
    RequireUvTestLayout(RequireValue(decoded), 0, "located asset");

    auto directory = ExecutableDirectory();
    Require(directory.HasValue() && directory.Value().is_absolute(), "executable directory is absolute");
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowImageLoaderTests", argc, argv);
}
