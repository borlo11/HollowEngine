#pragma once

// Wavefront MTL material library parser (CPU only, no files, no GPU).
//
// Supported
//   newmtl name              starts a material (the name is the rest of the line)
//   Kd r [g b]               diffuse (base) color, components in [0, 1]; one value means grey
//   map_Kd [options] file    diffuse texture; the file name is the rest of the line
//
// Everything else is *ignored and reported*, never silently dropped: other properties (Ka, Ks, Ke,
// Ns, Ni, d, Tr, Tf, illum, bump/displacement/decal maps, the PBR extension, ...) are collected in
// MtlLibrary::warnings, one entry per statement name with a count. The options of map_Kd (-s, -o,
// -t, -clamp, -blendu, ... ) are skipped correctly to find the file name but have no effect and are
// reported once. Malformed values are not fatal for a material library: the offending statement
// is ignored with a warning and the material keeps its default (Kd 0.8 0.8 0.8, no texture).
//   * Kd components above 1 are clamped to 1 (warning); negative or non-finite ones make the
//     statement invalid (warning, ignored). "Kd spectral ..." and "Kd xyz ..." are unsupported.
//   * A duplicate material name keeps the first definition; the later one is ignored (warning).
//   * Statements before the first newmtl, and materials without a name, are ignored (warning).
//
// Only NUL bytes (binary data), UTF-16 text and more materials than the limit fail the parse.

#include "Engine/Core/Result.h"

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hollow {

struct MtlMaterial {
    std::string name;
    std::array<float, 3> diffuse{0.8f, 0.8f, 0.8f}; // Kd, sRGB display values like every authored color
    std::string diffuseTexture;                      // map_Kd as written (relative reference), empty if none
};

struct MtlLimits {
    std::size_t maxMaterials = 4096;
    std::size_t maxWarnings = 64;
};

struct MtlLibrary {
    std::vector<MtlMaterial> materials;
    std::vector<std::string> warnings;
};

[[nodiscard]] Result<MtlLibrary> ParseMtl(std::string_view text, const MtlLimits& limits = {});

} // namespace hollow
