#include "Engine/Assets/ImageContainer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace hollow {
namespace {

constexpr std::array<std::uint8_t, 8> kPngSignature{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
constexpr std::size_t kPngChunkOverhead = 12; // length (4) + type (4) + CRC (4)
constexpr std::uint32_t kPngMaxChunkLength = 0x7FFFFFFFu;

constexpr std::array<std::uint32_t, 256> MakeCrcTable() noexcept {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t n = 0; n < 256; ++n) {
        std::uint32_t crc = n;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) != 0 ? (0xEDB88320u ^ (crc >> 1)) : (crc >> 1);
        }
        table[n] = crc;
    }
    return table;
}

constexpr std::array<std::uint32_t, 256> kCrcTable = MakeCrcTable();

[[nodiscard]] Error Damaged(std::string message) {
    return MakeError(ErrorCode::CorruptData, std::move(message));
}

[[nodiscard]] std::string Hex(std::uint32_t value, int digits) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string text(static_cast<std::size_t>(digits), '0');
    for (int i = digits - 1; i >= 0; --i) {
        text[static_cast<std::size_t>(i)] = kDigits[value & 0xFu];
        value >>= 4;
    }
    return "0x" + text;
}

[[nodiscard]] std::uint32_t BigEndian32(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 16)
        | (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) | static_cast<std::uint32_t>(bytes[offset + 3]);
}

[[nodiscard]] bool IsChunkLetter(std::uint8_t character) noexcept {
    return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
}

// The four type bytes of the chunk starting at `offset` (already known to be letters).
[[nodiscard]] std::string ChunkName(std::span<const std::uint8_t> bytes, std::size_t offset) {
    std::string name;
    for (std::size_t i = 0; i < 4; ++i) {
        name.push_back(static_cast<char>(bytes[offset + 4 + i]));
    }
    return name;
}

[[nodiscard]] Result<void> VerifyPng(std::span<const std::uint8_t> bytes) {
    std::size_t offset = kPngSignature.size();
    bool firstChunk = true;
    bool sawImageData = false;
    while (true) {
        const std::size_t remaining = bytes.size() - offset; // offset never exceeds the size
        if (remaining == 0) {
            return Damaged("the PNG data ends at byte " + std::to_string(offset)
                + " without an IEND chunk: the file is truncated.");
        }
        if (remaining < kPngChunkOverhead) {
            return Damaged("the PNG data ends inside a chunk header at byte " + std::to_string(offset)
                + ": the file is truncated.");
        }
        for (std::size_t i = 0; i < 4; ++i) {
            if (!IsChunkLetter(bytes[offset + 4 + i])) {
                return Damaged("the PNG chunk at byte " + std::to_string(offset)
                    + " has an invalid chunk type: the data is damaged.");
            }
        }
        const std::string name = ChunkName(bytes, offset);
        const std::uint32_t length = BigEndian32(bytes, offset);
        if (length > kPngMaxChunkLength) {
            return Damaged("the PNG chunk '" + name + "' at byte " + std::to_string(offset) + " declares "
                + std::to_string(length) + " bytes, more than the format allows: the data is damaged.");
        }
        if (length > remaining - kPngChunkOverhead) {
            return Damaged("the PNG chunk '" + name + "' at byte " + std::to_string(offset) + " declares "
                + std::to_string(length) + " bytes but only " + std::to_string(remaining - kPngChunkOverhead)
                + " remain: the file is truncated or damaged.");
        }

        const bool isHeader = name == "IHDR";
        if (firstChunk && !isHeader) {
            return Damaged("the first PNG chunk is '" + name + "' instead of IHDR: the data is damaged.");
        }
        if (!firstChunk && isHeader) {
            return Damaged("the PNG has a second IHDR chunk at byte " + std::to_string(offset)
                + ": the data is damaged.");
        }
        if (isHeader && length != 13) {
            return Damaged("the PNG header chunk (IHDR) is " + std::to_string(length)
                + " bytes long instead of 13: the data is damaged.");
        }

        const bool critical = (bytes[offset + 4] & 0x20u) == 0; // capital first letter
        if (critical) {
            const std::uint32_t stored = BigEndian32(bytes, offset + 8 + length);
            const std::uint32_t computed = Crc32(bytes.subspan(offset + 4, 4 + static_cast<std::size_t>(length)));
            if (stored != computed) {
                return Damaged("the PNG chunk '" + name + "' at byte " + std::to_string(offset)
                    + " fails its CRC-32 check (stored " + Hex(stored, 8) + ", computed " + Hex(computed, 8)
                    + "): the data is damaged.");
            }
        }

        if (name == "IEND") {
            if (length != 0) {
                return Damaged("the PNG end chunk (IEND) at byte " + std::to_string(offset)
                    + " is not empty: the data is damaged.");
            }
            if (!sawImageData) {
                return Damaged("the PNG contains no image data (no IDAT chunk before IEND).");
            }
            return {};
        }
        if (name == "IDAT") {
            sawImageData = true;
        }
        firstChunk = false;
        offset += kPngChunkOverhead + static_cast<std::size_t>(length);
    }
}

[[nodiscard]] bool IsJpegFrameMarker(std::uint8_t marker) noexcept {
    // SOF0..SOF15, except DHT (C4), JPG (C8) and DAC (CC), which share the range.
    return marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
}

[[nodiscard]] Result<void> VerifyJpeg(std::span<const std::uint8_t> bytes) {
    const std::size_t size = bytes.size();
    std::size_t position = 2; // just after SOI
    bool sawFrame = false;
    bool sawScan = false;
    while (position < size) {
        if (bytes[position] != 0xFF) {
            ++position; // entropy-coded data, or padding between segments
            continue;
        }
        std::size_t markerPosition = position + 1;
        while (markerPosition < size && bytes[markerPosition] == 0xFF) {
            ++markerPosition; // any number of fill bytes may precede a marker
        }
        if (markerPosition >= size) {
            break; // the data stops right after 0xFF bytes
        }
        const std::uint8_t marker = bytes[markerPosition];
        if (marker == 0x00) { // a stuffed 0xFF byte inside entropy-coded data
            position = markerPosition + 1;
            continue;
        }
        if (marker == 0xD9) { // EOI
            if (!sawFrame) {
                return Damaged("the JPEG end-of-image marker at byte " + std::to_string(markerPosition - 1)
                    + " comes before any frame header (SOF): the data is damaged.");
            }
            if (!sawScan) {
                return Damaged("the JPEG end-of-image marker at byte " + std::to_string(markerPosition - 1)
                    + " comes before any scan (SOS): the data is damaged.");
            }
            return {};
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) { // TEM, RSTn, SOI: no payload
            position = markerPosition + 1;
            continue;
        }

        // Every other marker introduces a segment whose two-byte length includes itself.
        const std::size_t available = size - markerPosition - 1;
        if (available < 2) {
            return Damaged("the JPEG data ends inside the marker segment " + Hex(marker, 2) + " at byte "
                + std::to_string(markerPosition - 1) + ": the file is truncated.");
        }
        const std::size_t length = (static_cast<std::size_t>(bytes[markerPosition + 1]) << 8)
            | static_cast<std::size_t>(bytes[markerPosition + 2]);
        if (length < 2) {
            return Damaged("the JPEG marker segment " + Hex(marker, 2) + " at byte "
                + std::to_string(markerPosition - 1) + " has the invalid length " + std::to_string(length)
                + ": the data is damaged.");
        }
        if (length > available) {
            return Damaged("the JPEG marker segment " + Hex(marker, 2) + " at byte "
                + std::to_string(markerPosition - 1) + " declares " + std::to_string(length)
                + " bytes but only " + std::to_string(available) + " remain: the file is truncated or damaged.");
        }
        if (IsJpegFrameMarker(marker)) {
            sawFrame = true;
        } else if (marker == 0xDA) { // SOS
            if (!sawFrame) {
                return Damaged("the JPEG scan at byte " + std::to_string(markerPosition - 1)
                    + " comes before any frame header (SOF): the data is damaged.");
            }
            sawScan = true;
        }
        position = markerPosition + 1 + length;
    }
    return Damaged("the JPEG data ends without an end-of-image marker (EOI): the file is truncated.");
}

} // namespace

std::uint32_t Crc32(std::span<const std::uint8_t> bytes, std::uint32_t seed) noexcept {
    std::uint32_t crc = ~seed;
    for (const std::uint8_t byte : bytes) {
        crc = kCrcTable[(crc ^ static_cast<std::uint32_t>(byte)) & 0xFFu] ^ (crc >> 8);
    }
    return ~crc;
}

Result<void> VerifyImageContainer(std::span<const std::uint8_t> bytes) {
    if (bytes.size() >= kPngSignature.size()
            && std::equal(kPngSignature.begin(), kPngSignature.end(), bytes.begin())) {
        return VerifyPng(bytes);
    }
    if (bytes.size() >= 3 && bytes[0] == 0xFF && bytes[1] == 0xD8 && bytes[2] == 0xFF) {
        return VerifyJpeg(bytes);
    }
    return {};
}

} // namespace hollow
