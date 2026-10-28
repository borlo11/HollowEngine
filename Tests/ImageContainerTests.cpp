// Tests of the PNG/JPEG completeness checks (Engine/Assets/ImageContainer.h). CPU only: no WIC, no
// GPU and no window, so they run anywhere and under sanitizers. The decoder-level consequences
// (WIC accepts truncated files, the loader must not) are tested in ImageLoaderTests.cpp.

#include "Engine/Assets/ImageContainer.h"

#include "TestFiles.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

using Bytes = std::vector<std::uint8_t>;

// A second, bitwise CRC-32 so the production table-driven one is compared with another
// implementation and not with itself.
std::uint32_t ReferenceCrc32(const Bytes& bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
        }
    }
    return ~crc;
}

Bytes Ascii(std::string_view text) {
    return Bytes(text.begin(), text.end());
}

void AppendBigEndian32(Bytes& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
    }
}

void Append(Bytes& out, const Bytes& more) {
    out.insert(out.end(), more.begin(), more.end());
}

// Deterministic filler that is not all zeros (a CRC over zeros hides ordering mistakes).
Bytes Pattern(std::size_t count, std::uint32_t seed = 1) {
    Bytes bytes(count);
    std::uint32_t state = seed * 2654435761u + 12345u;
    for (std::uint8_t& byte : bytes) {
        state = state * 1664525u + 1013904223u;
        byte = static_cast<std::uint8_t>(state >> 24);
    }
    return bytes;
}

// ------------------------------------------------------------------------------------------------
// PNG construction. `Chunk` writes a correct chunk; `Raw` lets a test lie about the length or CRC.
// ------------------------------------------------------------------------------------------------

struct PngBuilder {
    Bytes bytes{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

    PngBuilder& Raw(const std::string& type, std::uint32_t declaredLength, const Bytes& data, std::uint32_t crc) {
        AppendBigEndian32(bytes, declaredLength);
        Append(bytes, Ascii(type));
        Append(bytes, data);
        AppendBigEndian32(bytes, crc);
        return *this;
    }

    PngBuilder& Chunk(const std::string& type, const Bytes& data) {
        Bytes body = Ascii(type);
        Append(body, data);
        return Raw(type, static_cast<std::uint32_t>(data.size()), data, ReferenceCrc32(body));
    }

    // 8-bit RGB, 4 x 4, no interlace. The container check never looks inside, but the bytes are
    // what a real encoder writes.
    PngBuilder& Header() {
        Bytes ihdr;
        AppendBigEndian32(ihdr, 4);
        AppendBigEndian32(ihdr, 4);
        Append(ihdr, Bytes{8, 2, 0, 0, 0});
        return Chunk("IHDR", ihdr);
    }

    PngBuilder& ImageData(std::size_t size = 64, std::uint32_t seed = 3) { return Chunk("IDAT", Pattern(size, seed)); }
    PngBuilder& End() { return Chunk("IEND", {}); }
};

// A tEXt payload: keyword, NUL separator, text.
Bytes TextPayload() {
    Bytes payload = Ascii("Comment");
    payload.push_back(0);
    Append(payload, Ascii("hello"));
    return payload;
}

Bytes ValidPng() {
    PngBuilder png;
    png.Header().ImageData().End();
    return png.bytes;
}

// ------------------------------------------------------------------------------------------------
// JPEG construction (structure only: the container check never decodes the tables or the scan).
// ------------------------------------------------------------------------------------------------

Bytes Marker(std::uint8_t marker) {
    return Bytes{0xFF, marker};
}

Bytes Segment(std::uint8_t marker, const Bytes& payload) {
    Bytes bytes = Marker(marker);
    const std::size_t length = payload.size() + 2;
    bytes.push_back(static_cast<std::uint8_t>(length >> 8));
    bytes.push_back(static_cast<std::uint8_t>(length & 0xFF));
    Append(bytes, payload);
    return bytes;
}

// Entropy-coded data that contains everything the scanner must step over: a stuffed 0xFF (FF 00),
// a restart marker (FF D0) and a run of fill bytes before a restart marker.
Bytes EntropyData() {
    return Bytes{0x12, 0xFF, 0x00, 0x34, 0xFF, 0xD0, 0x56, 0x9A, 0xFF, 0xFF, 0xFF, 0xD1, 0x78, 0xFF, 0x00};
}

Bytes JpegWith(const Bytes& frameAndScan, bool endOfImage) {
    Bytes jpeg = Marker(0xD8);
    Bytes app0 = Ascii("JFIF");
    Append(app0, Bytes{0, 1, 1, 0, 0, 1, 0, 1, 0, 0});
    Append(jpeg, Segment(0xE0, app0));
    Append(jpeg, Segment(0xDB, Pattern(65, 5)));                          // DQT
    Append(jpeg, frameAndScan);
    if (endOfImage) {
        Append(jpeg, Marker(0xD9));
    }
    return jpeg;
}

Bytes BaselineFrameAndScan() {
    Bytes bytes = Segment(0xC0, Pattern(15, 6));  // SOF0
    Append(bytes, Segment(0xC4, Pattern(20, 7))); // DHT
    Append(bytes, Segment(0xDA, Pattern(10, 8))); // SOS
    Append(bytes, EntropyData());
    return bytes;
}

Bytes ValidJpeg() {
    return JpegWith(BaselineFrameAndScan(), true);
}

// ------------------------------------------------------------------------------------------------

Bytes Prefix(const Bytes& bytes, std::size_t count) {
    return Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(std::min(count, bytes.size())));
}

Result<void> Verify(const Bytes& bytes) {
    return VerifyImageContainer(bytes);
}

void RequireAccepted(const Bytes& bytes, const std::string& what) {
    auto result = Verify(bytes);
    Require(result.HasValue(), what + " must be accepted: " + (result.HasValue() ? "" : result.GetError().Describe()));
}

void RequireRejected(const Bytes& bytes, std::string_view needle, const std::string& what) {
    auto result = Verify(bytes);
    Require(!result.HasValue(), what + " must be rejected");
    RequireEqual(result.GetError().code, ErrorCode::CorruptData, what + ": error code");
    Require(result.GetError().message.find(needle) != std::string::npos,
        what + ": the message should mention '" + std::string(needle) + "' but is: " + result.GetError().message);
}

Bytes ReadFixture(const char* relative) {
    return ReadAllBytes(TestAssetsDirectory() / relative);
}

// Byte spans of the chunks of a PNG built by PngBuilder: {start, end, critical}.
struct ChunkSpan {
    std::size_t start = 0;
    std::size_t end = 0;
    bool critical = true;
};

std::vector<ChunkSpan> ChunkSpans(const Bytes& png) {
    std::vector<ChunkSpan> spans;
    std::size_t offset = 8;
    while (offset + 12 <= png.size()) {
        const std::size_t length = (static_cast<std::size_t>(png[offset]) << 24) | (static_cast<std::size_t>(png[offset + 1]) << 16)
            | (static_cast<std::size_t>(png[offset + 2]) << 8) | static_cast<std::size_t>(png[offset + 3]);
        spans.push_back({offset, offset + 12 + length, (png[offset + 4] & 0x20) == 0});
        offset += 12 + length;
    }
    return spans;
}

} // namespace

// ================================================================================================
// CRC-32
// ================================================================================================

HOLLOW_TEST(Crc32_MatchesPublishedAndReferenceValues) {
    RequireEqual(Crc32({}), 0u, "empty input");
    RequireEqual(Crc32(Ascii("123456789")), 0xCBF43926u, "the standard check value");
    RequireEqual(Crc32(Ascii("a")), 0xE8B7BE43u, "'a'");
    RequireEqual(Crc32(Ascii("abc")), 0x352441C2u, "'abc'");
    RequireEqual(Crc32(Ascii("IEND")), 0xAE426082u, "the CRC every PNG ends with");
    RequireEqual(Crc32(Bytes(32, 0x00)), 0x190A55ADu, "32 zero bytes");
    RequireEqual(Crc32(Bytes(32, 0xFF)), 0xFF6CAB0Bu, "32 bytes of 0xFF");

    for (std::size_t length = 0; length <= 300; ++length) {
        const Bytes data = Pattern(length, static_cast<std::uint32_t>(length) + 11);
        RequireEqual(Crc32(data), ReferenceCrc32(data), "length " + std::to_string(length));
    }
}

HOLLOW_TEST(Crc32_CanBeContinuedFromAnEarlierResult) {
    const Bytes data = Pattern(257, 99);
    const std::uint32_t whole = Crc32(data);
    for (std::size_t split = 0; split <= data.size(); ++split) {
        const std::span<const std::uint8_t> all(data);
        const std::uint32_t first = Crc32(all.first(split));
        RequireEqual(Crc32(all.subspan(split), first), whole, "split at " + std::to_string(split));
    }
}

// ================================================================================================
// PNG
// ================================================================================================

HOLLOW_TEST(Png_CompleteFilesAreAccepted) {
    RequireAccepted(ValidPng(), "a minimal PNG");

    PngBuilder rich;
    rich.Header();
    rich.Chunk("gAMA", Pattern(4, 1)).Chunk("pHYs", Pattern(9, 2)).Chunk("tEXt", TextPayload());
    rich.Chunk("PLTE", Pattern(12, 3));
    rich.ImageData(40, 4).ImageData(1, 5).ImageData(0, 6); // several IDAT chunks, one of them empty
    rich.Chunk("tIME", Pattern(7, 7));
    rich.End();
    RequireAccepted(rich.bytes, "a PNG with ancillary chunks, a palette and several IDAT chunks");

    Bytes trailing = ValidPng();
    Append(trailing, Pattern(300, 8));
    RequireAccepted(trailing, "bytes after IEND are ignored");
}

HOLLOW_TEST(Png_AncillaryChunksWithBadChecksumsAreToleratedLikeLibpngDoes) {
    PngBuilder png;
    png.Header();
    png.Raw("tEXt", 5, Ascii("hello"), 0xDEADBEEFu); // ancillary: first letter lower case
    png.ImageData().End();
    RequireAccepted(png.bytes, "an ancillary chunk with a wrong CRC");

    // A critical chunk of an unknown name is still a critical chunk: its CRC is verified (and a
    // decoder decides what to do with it).
    PngBuilder unknownGood;
    unknownGood.Header().Chunk("ABCD", Pattern(3, 1)).ImageData().End();
    RequireAccepted(unknownGood.bytes, "an unknown critical chunk with a correct CRC");
    PngBuilder unknownBad;
    unknownBad.Header();
    unknownBad.Raw("ABCD", 3, Pattern(3, 1), 0u);
    unknownBad.ImageData().End();
    RequireRejected(unknownBad.bytes, "'ABCD'", "an unknown critical chunk with a wrong CRC");
}

HOLLOW_TEST(Png_ShippedFixturesAreAccepted) {
    const std::filesystem::path directory = TestAssetsDirectory() / "Textures";
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file()) files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    std::size_t checked = 0;
    for (const auto& file : files) {
        RequireAccepted(ReadAllBytes(file), file.filename().string());
        ++checked;
    }
    Require(checked >= 9, "the texture fixtures were found (" + std::to_string(checked) + ")");
}

HOLLOW_TEST(Png_EveryTruncationOfASmallRealFileIsRejected) {
    const Bytes png = ReadFixture("Textures/hollow_uvtest.png");
    for (std::size_t length = 0; length < png.size(); ++length) {
        const Bytes cut = Prefix(png, length);
        if (length < 8) {
            RequireAccepted(cut, "a prefix shorter than the PNG signature is not recognized as PNG (" + std::to_string(length) + ")");
        } else {
            RequireRejected(cut, "truncated", "the first " + std::to_string(length) + " of " + std::to_string(png.size()) + " bytes");
        }
    }
    RequireAccepted(png, "the complete file");
}

HOLLOW_TEST(Png_TruncationsOfALargerRealFileAreRejectedAtEveryInterestingPlace) {
    const Bytes png = ReadFixture("Textures/hollow_ground.png");
    Require(png.size() > 20000, "the fixture is the large one");
    std::vector<std::size_t> cuts;
    for (std::size_t length = 8; length < 90; ++length) { // signature, IHDR and the start of IDAT
        cuts.push_back(length);
    }
    for (std::size_t back = 1; back <= 60; ++back) {      // the end of IDAT and the whole IEND chunk
        cuts.push_back(png.size() - back);
    }
    for (std::size_t length = 90; length < png.size(); length += 211) {
        cuts.push_back(length);
    }
    for (const std::size_t length : cuts) {
        RequireRejected(Prefix(png, length), "truncated", "the first " + std::to_string(length) + " bytes");
    }
}

HOLLOW_TEST(Png_EverySingleBitFlipInACriticalChunkIsRejected) {
    PngBuilder png;
    png.Header();
    png.Chunk("tEXt", TextPayload());
    png.ImageData(48, 9).End();
    const Bytes original = png.bytes;
    const std::vector<ChunkSpan> spans = ChunkSpans(original);
    RequireEqual(spans.size(), std::size_t{4}, "IHDR, tEXt, IDAT, IEND");
    Require(!spans[1].critical && spans[0].critical && spans[2].critical && spans[3].critical, "chunk classes");

    std::size_t flips = 0;
    for (std::size_t index = 0; index < spans.size(); ++index) {
        if (!spans[index].critical) {
            continue;
        }
        for (std::size_t position = spans[index].start; position < spans[index].end; ++position) {
            for (int bit = 0; bit < 8; ++bit) {
                Bytes damaged = original;
                damaged[position] = static_cast<std::uint8_t>(damaged[position] ^ (1u << bit));
                auto result = Verify(damaged);
                Require(!result.HasValue(), "flipping bit " + std::to_string(bit) + " of byte " + std::to_string(position)
                    + " (chunk " + std::to_string(index) + ") went unnoticed");
                RequireEqual(result.GetError().code, ErrorCode::CorruptData, "error code at byte " + std::to_string(position));
                ++flips;
            }
        }
    }
    Require(flips > 700, "a meaningful number of flips was tried (" + std::to_string(flips) + ")");

    // Damage inside the ancillary chunk's payload or CRC is metadata damage: tolerated.
    const ChunkSpan& text = spans[1];
    for (std::size_t position = text.start + 8; position < text.end; ++position) {
        Bytes damaged = original;
        damaged[position] = static_cast<std::uint8_t>(damaged[position] ^ 0x10u);
        RequireAccepted(damaged, "damage in the ancillary chunk at byte " + std::to_string(position));
    }
}

HOLLOW_TEST(Png_DamageToTheSignatureLeavesTheVerdictToTheDecoder) {
    const Bytes original = ValidPng();
    for (std::size_t position = 0; position < 8; ++position) {
        Bytes damaged = original;
        damaged[position] = static_cast<std::uint8_t>(damaged[position] ^ 0x01u);
        RequireAccepted(damaged, "a damaged signature byte " + std::to_string(position)
            + " is not recognized as PNG, so it is not judged here");
    }
}

HOLLOW_TEST(Png_StructuralProblemsAreReportedWithTheirReason) {
    const Bytes signature = PngBuilder().bytes;

    RequireRejected(signature, "without an IEND chunk", "a signature and nothing else");
    RequireRejected(signature, "byte 8", "the offset of the missing chunk is reported");

    {
        PngBuilder png;
        png.Header().ImageData();
        RequireRejected(png.bytes, "without an IEND chunk", "no IEND");
        RequireRejected(png.bytes, "truncated", "no IEND is a truncation");
    }
    {
        PngBuilder png;
        png.Header().ImageData();
        Append(png.bytes, Pattern(5, 1));
        RequireRejected(png.bytes, "inside a chunk header", "a stub of a chunk header");
    }
    {
        PngBuilder png;
        png.Header().End();
        RequireRejected(png.bytes, "no image data", "IEND without any IDAT");
    }
    {
        PngBuilder png;
        png.ImageData().Header().End();
        RequireRejected(png.bytes, "instead of IHDR", "IDAT before IHDR");
    }
    {
        PngBuilder png;
        png.Header().Header().ImageData().End();
        RequireRejected(png.bytes, "second IHDR", "a repeated IHDR");
    }
    {
        PngBuilder png;
        png.Chunk("IHDR", Pattern(12, 1)).ImageData().End();
        RequireRejected(png.bytes, "instead of 13", "a short IHDR");
    }
    {
        PngBuilder png;
        png.Header();
        png.Raw("IDAT", 4, Pattern(4, 2), 0x12345678u).End();
        RequireRejected(png.bytes, "CRC-32", "a wrong IDAT checksum");
        RequireRejected(png.bytes, "'IDAT' at byte 33", "the checksum error names the chunk and its offset");
    }
    {
        PngBuilder png;
        png.Header();
        png.Raw("IDAT", 1000, Pattern(10, 1), 0u);
        RequireRejected(png.bytes, "declares 1000 bytes but only", "a chunk longer than the file");
    }
    for (const std::uint32_t length : {0x80000000u, 0xFFFFFFFFu, 0xFFFFFFF4u}) {
        PngBuilder png;
        png.Header();
        png.Raw("IDAT", length, Pattern(10, 1), 0u);
        RequireRejected(png.bytes, "more than the format allows", "declared length " + std::to_string(length));
    }
    for (const char* type : {"ID4T", "I DT", "\x01\x02\x03\x04"}) {
        PngBuilder png;
        png.Header();
        png.Raw(type, 2, Pattern(2, 1), 0u);
        RequireRejected(png.bytes, "invalid chunk type", "chunk type " + std::to_string(static_cast<unsigned char>(type[0])));
    }
    {
        PngBuilder png;
        png.Header().ImageData();
        png.Chunk("IEND", Pattern(2, 1));
        RequireRejected(png.bytes, "not empty", "IEND with a payload");
    }
}

HOLLOW_TEST(Png_AHugeChunkIsCheckedWithoutOverflowOrSurprises) {
    PngBuilder png;
    png.Header();
    {
        // 16 MiB: the length field needs more than 24 bits. The checksum comes from the production
        // function here (the bitwise reference would take seconds in a Debug build); that function
        // is verified against the reference and the published values in the CRC tests above.
        const Bytes data = Pattern(16u * 1024u * 1024u, 21);
        Bytes body = Ascii("IDAT");
        Append(body, data);
        png.Raw("IDAT", static_cast<std::uint32_t>(data.size()), data, Crc32(body));
    }
    png.End();
    RequireAccepted(png.bytes, "a PNG with a 16 MiB IDAT chunk");

    Bytes damaged = png.bytes;
    damaged[damaged.size() / 2] = static_cast<std::uint8_t>(damaged[damaged.size() / 2] ^ 0x80u);
    RequireRejected(damaged, "CRC-32", "one damaged byte in the middle of 16 MiB");
    RequireRejected(Prefix(png.bytes, png.bytes.size() - 13), "truncated", "16 MiB PNG without most of IEND");
}

// ================================================================================================
// JPEG
// ================================================================================================

HOLLOW_TEST(Jpeg_CompleteFilesAreAccepted) {
    RequireAccepted(ValidJpeg(), "a minimal JPEG");

    Bytes fill = JpegWith(BaselineFrameAndScan(), false);
    Append(fill, Bytes{0xFF, 0xFF, 0xFF, 0xD9});
    RequireAccepted(fill, "fill bytes before EOI");

    Bytes trailing = ValidJpeg();
    Append(trailing, Pattern(100, 4));
    Append(trailing, Marker(0xD9));
    RequireAccepted(trailing, "bytes after EOI are ignored");

    // Progressive: a frame, a first scan, a table, a second scan.
    Bytes progressive = Segment(0xC2, Pattern(15, 1));
    Append(progressive, Segment(0xDA, Pattern(6, 2)));
    Append(progressive, EntropyData());
    Append(progressive, Segment(0xC4, Pattern(20, 3)));
    Append(progressive, Segment(0xDA, Pattern(6, 4)));
    Append(progressive, EntropyData());
    RequireAccepted(JpegWith(progressive, true), "a progressive JPEG with two scans");

    // Markers without a payload in the header area (TEM, RSTn, a second SOI).
    Bytes odd = Marker(0x01);
    Append(odd, Marker(0xD0));
    Append(odd, Marker(0xD8));
    Append(odd, BaselineFrameAndScan());
    RequireAccepted(JpegWith(odd, true), "standalone markers between segments");
}

HOLLOW_TEST(Jpeg_SegmentsAreSkippedByLengthNotSearchedForTheEndMarker) {
    // An EXIF thumbnail ends with FF D9 *inside* an APP1 segment. That must not be mistaken for the
    // end of the image: with the real EOI present the file is accepted, without it the file is
    // truncated even though the bytes FF D9 occur in it.
    Bytes withThumbnail = Marker(0xD8);
    Bytes exif = Ascii("Exif");
    Append(exif, Bytes{0xFF, 0xD8, 0xFF, 0xDB, 0x12, 0x34, 0xFF, 0xD9});
    Append(withThumbnail, Segment(0xE1, exif));
    Append(withThumbnail, BaselineFrameAndScan());
    Bytes complete = withThumbnail;
    Append(complete, Marker(0xD9));
    RequireAccepted(complete, "a JPEG with an embedded thumbnail");
    RequireRejected(withThumbnail, "without an end-of-image marker", "the same JPEG without its own EOI");
}

HOLLOW_TEST(Jpeg_EveryTruncationOfARealFileIsRejected) {
    const Bytes jpeg = ReadFixture("Textures/hollow_uvtest.jpg");
    Require(jpeg.size() > 1000, "the fixture was read");
    for (std::size_t length = 0; length < jpeg.size(); ++length) {
        const Bytes cut = Prefix(jpeg, length);
        if (length < 3) {
            RequireAccepted(cut, "a prefix shorter than SOI + marker is not recognized as JPEG (" + std::to_string(length) + ")");
        } else {
            RequireRejected(cut, "truncated", "the first " + std::to_string(length) + " of " + std::to_string(jpeg.size()) + " bytes");
        }
    }
    RequireAccepted(jpeg, "the complete file");

    const Bytes built = ValidJpeg();
    for (std::size_t length = 3; length < built.size(); ++length) {
        RequireRejected(Prefix(built, length), "truncated", "the first " + std::to_string(length) + " bytes of the built JPEG");
    }
}

HOLLOW_TEST(Jpeg_StructuralProblemsAreReportedWithTheirReason) {
    RequireRejected(JpegWith(BaselineFrameAndScan(), false), "without an end-of-image marker", "no EOI");

    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Segment(0xDB, Pattern(65, 1)));
        Append(jpeg, Marker(0xD9));
        RequireRejected(jpeg, "before any frame header", "EOI right after the tables");
    }
    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Segment(0xC0, Pattern(15, 1)));
        Append(jpeg, Marker(0xD9));
        RequireRejected(jpeg, "before any scan", "EOI after the frame header but before a scan");
    }
    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Segment(0xDA, Pattern(10, 1)));
        Append(jpeg, EntropyData());
        Append(jpeg, Segment(0xC0, Pattern(15, 1)));
        Append(jpeg, Marker(0xD9));
        RequireRejected(jpeg, "comes before any frame header", "a scan before the frame header");
    }
    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Bytes{0xFF, 0xDB, 0x00, 0x01, 0x00, 0x00});
        Append(jpeg, BaselineFrameAndScan());
        Append(jpeg, Marker(0xD9));
        RequireRejected(jpeg, "invalid length 1", "a segment length below the minimum of 2");
    }
    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Bytes{0xFF, 0xDB, 0x02, 0x00, 0x00}); // declares 512 bytes
        RequireRejected(jpeg, "declares 512 bytes but only", "a segment longer than the data");
    }
    {
        Bytes jpeg = Marker(0xD8);
        Append(jpeg, Bytes{0xFF, 0xE0}); // marker and nothing else
        RequireRejected(jpeg, "inside the marker segment 0xE0", "the data ends right after a marker");
        jpeg.push_back(0x00);            // half of the length field
        RequireRejected(jpeg, "inside the marker segment 0xE0", "the data ends inside the length field");
    }
    {
        Bytes jpeg = JpegWith(BaselineFrameAndScan(), false);
        Append(jpeg, Bytes{0xFF, 0xFF, 0xFF});
        RequireRejected(jpeg, "without an end-of-image marker", "the data ends in fill bytes");
    }
}

// ================================================================================================
// Everything else
// ================================================================================================

HOLLOW_TEST(OtherDataIsNotJudgedHere) {
    RequireAccepted({}, "empty input");
    RequireAccepted(Ascii("this is not an image\n"), "text");
    RequireAccepted(Bytes{'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0}, "a GIF header");
    RequireAccepted(ReadFixture("Textures/hollow_uvtest.bmp"), "a complete BMP");
    RequireAccepted(Prefix(ReadFixture("Textures/hollow_uvtest.bmp"), 20), "a truncated BMP (WIC rejects those itself)");
    RequireAccepted(Bytes{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A}, "seven bytes of a PNG signature");
    RequireAccepted(Bytes{0xFF, 0xD8}, "SOI alone");
    RequireAccepted(Bytes{0xFF, 0xD8, 0x00, 0x00}, "SOI not followed by a marker");
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowImageContainerTests", argc, argv);
}
