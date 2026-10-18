#pragma once

// Completeness checks for encoded PNG and JPEG files, performed on the raw bytes before the
// platform decoder sees them. Pure CPU code with no Windows dependency.
//
// Why this exists. The Windows Imaging Component reports success for damaged input that a texture
// loader must not accept. Measured with a probe on the development PC (Windows 11, see PC_CHECK.md):
//   * a PNG cut anywhere after its header decodes *without any error* into an image that is black
//     (or transparent) from the cut onwards - even a file missing only its last byte;
//   * bytes damaged inside the compressed data and wrong chunk CRCs are not noticed either;
//   * a JPEG that stops in the middle of its scan decodes with grey in place of the missing part.
// (A BMP cut short *is* rejected by WIC, so BMP needs no check here.) A texture that silently turns
// black is worse than a clear error, so the loader first verifies the container itself:
//
//   PNG   signature; IHDR first and 13 bytes long; every chunk header plausible and the chunk fully
//         inside the file; the CRC-32 of every *critical* chunk (IHDR, PLTE, IDAT, IEND, and any
//         other chunk whose name starts with a capital) correct; at least one IDAT; an empty IEND.
//         Bytes after IEND are ignored.
//   JPEG  SOI; every marker segment complete; a frame header (SOF) and a scan (SOS) before the
//         end-of-image marker; the EOI marker itself. Bytes after EOI are ignored.
//
// What is *not* checked, because only a decoder can: the contents of the compressed streams (zlib,
// Huffman), the CRC of ancillary PNG chunks (metadata the engine ignores; libpng tolerates them
// too), and anything about the pixels. A file that passes is therefore complete and its framing is
// intact, but its compressed data may still decode to noise if it was damaged and re-checksummed; a
// file that fails is certainly truncated or damaged. Data that is neither PNG nor JPEG - BMP, GIF,
// text, empty input - passes through unjudged and the decoder decides.

#include "Engine/Core/Result.h"

#include <cstdint>
#include <span>

namespace hollow {

// CRC-32 as used by PNG, zlib and gzip (reflected, polynomial 0xEDB88320, initial and final
// inversion). `seed` is the result for the preceding bytes, so a checksum can be continued:
// Crc32(b, Crc32(a)) == Crc32(a followed by b). The empty input with seed 0 yields 0.
[[nodiscard]] std::uint32_t Crc32(std::span<const std::uint8_t> bytes, std::uint32_t seed = 0) noexcept;

// Returns success for complete (or unrecognized) data and ErrorCode::CorruptData, with a message
// that says what is wrong and where (a byte offset), for a truncated or damaged PNG/JPEG.
[[nodiscard]] Result<void> VerifyImageContainer(std::span<const std::uint8_t> bytes);

} // namespace hollow
