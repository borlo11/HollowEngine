#pragma once

// Wavefront OBJ geometry parser. Pure CPU code: it turns text into vertex/index lists and never
// touches a file, a GPU or any Windows API, so it is tested without a window or a device.
//
// Supported statements
//   v x y z [w]  | v x y z r g b   position (w is ignored; the colors too unless
//                                    ObjOptions::importVertexColors is set, see warnings)
//   vt u [v [w]]                     texture coordinate (a missing v is 0, w is ignored)
//   vn x y z                         normal (any length; normalized on import)
//   f a b c ...                      polygon with 3 or more corners; each corner is v, v/vt, v//vn or v/vt/vn
//   o name | g names                 starts a new part (see "Parts")
//   usemtl name                      material of the following faces
//   mtllib file [file ...]           material libraries (collected, loaded by ModelLoader)
//
// Conventions of the imported mesh (documented in README.md)
//   * The file is read as right-handed with counter-clockwise front faces, +Y up, and converted to
//     the engine's left-handed, clockwise-front convention: Z is negated in positions and
//     normals and the order of every triangle is reversed. Models keep their handedness (text on
//     a surface is not mirrored) and their front faces stay the front faces.
//   * Texture coordinates are flipped vertically (v' = 1 - v): OBJ has its origin at the bottom
//     left of the image, the engine at the top left.
//   * Faces with more than three corners are triangulated as a fan from the first corner. This is
//     exact for convex, planar polygons; a concave or non-planar polygon is reported in the
//     warnings and may render incorrectly.
//   * Indices are 1-based; negative indices count back from the last element defined *before* the
//     face (-1 is the most recent). Zero and out-of-range references are errors.
//   * Corners without a normal receive the flat normal of their triangle (no smoothing is
//     inferred; smoothing groups "s" are ignored). Corners without texture coordinates get (0, 0).
//     A zero-length "vn" counts as a missing normal.
//   * Triangles without area are removed and reported: collinear or coincident corners, and also a
//     hair-thin needle whose first two edges enclose an angle with a sine below 1e-10.
//   * Identical vertices (same position, texture coordinate and normal) are stored once per part.
//
// Parts
//   Faces are grouped by (name of the most recent "o" or "g", material of the most recent
//   "usemtl"). A part is created by its first face and later faces with the same pair are added
//   to it, wherever they appear in the file. Parts come out in order of first appearance. Faces
//   before any "o"/"g" belong to the unnamed part; a part without usable triangles is dropped.
//
// Errors and warnings
//   Structural problems make the whole file fail with a message that names the line: malformed
//   or non-finite numbers, wrong operand counts, zero or out-of-range indices, faces with fewer
//   than three corners, NUL bytes (binary data), UTF-16 text and exceeded limits. Everything
//   else that a loader can sensibly survive is collected in ObjModel::warnings: unsupported
//   statements (each reported once), ignored colors and smoothing groups, generated normals,
//   removed degenerate triangles, concave polygons. A file that yields no triangle is an error.

#include "Engine/Assets/MeshData.h"
#include "Engine/Core/Result.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hollow {

// Resource limits. They keep hostile or accidental huge files from exhausting memory and are
// configurable so that tests can exercise them with tiny inputs.
struct ObjLimits {
    std::size_t maxPositions = 4'000'000;       // also the limit for "vt" and "vn" entries
    std::size_t maxFaceCorners = 1024;
    std::size_t maxParts = 4096;
    std::size_t maxVerticesPerPart = kMaxMeshVertices;
    std::size_t maxTriangles = kMaxMeshIndices / 3;
    std::size_t maxWarnings = 64;
};

struct ObjOptions {
    ObjLimits limits;
    // false (default): "v x y z r g b" colors are ignored and reported, every vertex is white.
    // true: they become the vertex colors (sRGB display values, clamped to [0, 1], alpha 1) and
    // positions without colors are white. Vertices that differ only in color stay separate.
    bool importVertexColors = false;
};

struct ObjPart {
    std::string name;         // "o"/"g" name; empty for faces before any
    std::string materialName; // "usemtl" name; empty when none was active
    MeshData mesh;            // vertices (white vertex color) and clockwise triangles
};

struct ObjStats {
    std::size_t lines = 0;
    std::size_t positions = 0;
    std::size_t texCoords = 0;
    std::size_t normals = 0;
    std::size_t faces = 0;               // "f" statements read
    std::size_t triangles = 0;           // triangles produced
    std::size_t degenerateTriangles = 0; // removed
    std::size_t generatedNormals = 0;    // corners that received a flat normal
    std::size_t defaultedTexCoords = 0;  // corners that received (0, 0)
};

struct ObjModel {
    std::vector<ObjPart> parts;                 // at least one, each with at least one triangle
    std::vector<std::string> materialLibraries; // "mtllib" names, in order, without duplicates
    std::vector<std::string> warnings;
    ObjStats stats;
};

[[nodiscard]] Result<ObjModel> ParseObj(std::string_view text, const ObjOptions& options = {});

} // namespace hollow
