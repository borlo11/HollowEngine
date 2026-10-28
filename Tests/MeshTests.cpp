// CPU-only tests of the static mesh pipeline (0.10): the text scanner, mesh validation and bounds,
// the Wavefront OBJ and MTL parsers and the model loader that joins them. Needs no GPU, window or
// Windows API; the OBJ/MTL files it reads are the fixtures copied from Tests/Fixtures and the
// shipped model in Assets/Models.

#include "Engine/Assets/AssetPath.h"
#include "Engine/Assets/AssetResolver.h"
#include "Engine/Assets/ImageContainer.h"
#include "Engine/Assets/MeshData.h"
#include "Engine/Assets/ModelLoader.h"
#include "Engine/Assets/MtlParser.h"
#include "Engine/Assets/ObjParser.h"
#include "Engine/Assets/TextScan.h"
#include "Engine/Core/Result.h"

#include "TestFiles.h"
#include "TestSupport.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace hollow;
using namespace hollow::test;

namespace {

// ------------------------------------------------------------------------------ helpers ------

struct Vec {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

Vec Sub(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec Cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double Dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Length(const Vec& a) { return std::sqrt(Dot(a, a)); }

Vec PositionOf(const ColoredVertex& vertex) { return {vertex.position[0], vertex.position[1], vertex.position[2]}; }
Vec NormalOf(const ColoredVertex& vertex) { return {vertex.normal[0], vertex.normal[1], vertex.normal[2]}; }

using Triangle = std::array<std::array<float, 3>, 3>;

Triangle TriangleAt(const MeshData& mesh, std::size_t triangle) {
    Triangle result{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
        result[corner] = mesh.vertices[mesh.indices[triangle * 3 + corner]].position;
    }
    return result;
}

// Cyclic rotation that puts the smallest corner first: two triangles with the same corners in the
// same orientation compare equal, whatever corner the file started with.
Triangle Canonical(Triangle triangle) {
    std::size_t first = 0;
    for (std::size_t i = 1; i < 3; ++i) {
        if (triangle[i] < triangle[first]) {
            first = i;
        }
    }
    std::rotate(triangle.begin(), triangle.begin() + static_cast<std::ptrdiff_t>(first), triangle.end());
    return triangle;
}

std::vector<Triangle> CanonicalTriangles(const MeshData& mesh) {
    std::vector<Triangle> triangles;
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        triangles.push_back(Canonical(TriangleAt(mesh, t)));
    }
    return triangles;
}

Triangle Tri(std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c) {
    return Canonical(Triangle{a, b, c});
}

bool HasTriangle(const MeshData& mesh, const Triangle& expected) {
    const Triangle wanted = Canonical(expected);
    for (const Triangle& candidate : CanonicalTriangles(mesh)) {
        if (candidate == wanted) {
            return true;
        }
    }
    return false;
}

// Geometric normal of one triangle in the engine's convention (clockwise front, left-handed): the
// cross product of the first two edges points to the front.
Vec FrontNormal(const MeshData& mesh, std::size_t triangle) {
    const Vec a = PositionOf(mesh.vertices[mesh.indices[triangle * 3]]);
    const Vec b = PositionOf(mesh.vertices[mesh.indices[triangle * 3 + 1]]);
    const Vec c = PositionOf(mesh.vertices[mesh.indices[triangle * 3 + 2]]);
    const Vec n = Cross(Sub(b, a), Sub(c, a));
    const double length = Length(n);
    return length > 0.0 ? Vec{n.x / length, n.y / length, n.z / length} : Vec{};
}

// Every corner normal must lie on the same side as the winding says the front is, and be unit
// length. This is what keeps a model from being lit (or culled) inside out.
void RequireNormalsAgreeWithWinding(const MeshData& mesh, std::string_view label) {
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        const Vec front = FrontNormal(mesh, t);
        Require(Length(front) > 0.5, std::string(label) + ": triangle " + std::to_string(t) + " has no area");
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const Vec normal = NormalOf(mesh.vertices[mesh.indices[t * 3 + corner]]);
            RequireNear(Length(normal), 1.0, 1.0e-5, std::string(label) + ": triangle " + std::to_string(t)
                + " corner " + std::to_string(corner) + " normal is unit length");
            Require(Dot(front, normal) > 0.5, std::string(label) + ": triangle " + std::to_string(t) + " corner "
                + std::to_string(corner) + " normal points away from the winding's front side");
        }
    }
}

bool HasWarning(const std::vector<std::string>& warnings, std::string_view needle) {
    return std::any_of(warnings.begin(), warnings.end(),
        [&](const std::string& warning) { return warning.find(needle) != std::string::npos; });
}

std::string AllWarnings(const std::vector<std::string>& warnings) {
    std::string text;
    for (const std::string& warning : warnings) {
        text += "\n    - " + warning;
    }
    return warnings.empty() ? std::string(" (none)") : text;
}

void RequireWarning(const std::vector<std::string>& warnings, std::string_view needle,
        std::source_location location = std::source_location::current()) {
    if (!HasWarning(warnings, needle)) {
        throw TestFailure(detail::Where(location) + ": no warning mentions '" + std::string(needle)
            + "'; the warnings are:" + AllWarnings(warnings));
    }
}

void RequireNoWarnings(const std::vector<std::string>& warnings,
        std::source_location location = std::source_location::current()) {
    if (!warnings.empty()) {
        throw TestFailure(detail::Where(location) + ": expected no warnings but got:" + AllWarnings(warnings));
    }
}

ObjModel Parse(std::string_view text, const ObjOptions& options = {},
        std::source_location location = std::source_location::current()) {
    return RequireValue(ParseObj(text, options), location);
}

MtlLibrary ParseMaterials(std::string_view text, const MtlLimits& limits = {},
        std::source_location location = std::source_location::current()) {
    return RequireValue(ParseMtl(text, limits), location);
}

const ObjPart& OnlyPart(const ObjModel& model) {
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "the model has exactly one part");
    return model.parts[0];
}

// Two meshes with bit-identical vertices and indices.
bool SameMesh(const MeshData& a, const MeshData& b) {
    return a.indices == b.indices && a.vertices.size() == b.vertices.size()
        && std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(ColoredVertex)) == 0;
}

const std::string kTriangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";

AssetResolver FixtureResolver() {
    return RequireValue(AssetResolver::Create(TestFixturesDirectory()));
}

AssetPath Path(std::string_view text) {
    return RequireValue(AssetPath::Parse(text));
}

std::string ReadFixtureText(std::string_view name) {
    const std::vector<std::uint8_t> bytes = ReadAllBytes(TestFixturesDirectory() / "Models" / std::string(name));
    return std::string(bytes.begin(), bytes.end());
}

Result<ModelData> LoadFixture(std::string_view name, const ModelLoadOptions& options = {}) {
    return LoadModelData(FixtureResolver(), Path("Models/" + std::string(name)), options);
}

} // namespace

// ----------------------------------------------------------------- text scanner -------------

HOLLOW_TEST(TextScan_LineReaderSplitsLinesAndNumbersThemExactly) {
    struct Line {
        std::size_t number;
        std::string text;
    };
    const auto collect = [](std::string_view text) {
        textscan::LineReader reader(text);
        std::vector<Line> lines;
        std::string_view line;
        std::size_t number = 0;
        while (reader.Next(line, number)) {
            lines.push_back({number, std::string(line)});
        }
        return lines;
    };

    // LF, CRLF and a lone CR all end a line; the last line needs no terminator.
    auto lines = collect("a\nb\r\nc\rd");
    RequireEqual(lines.size(), static_cast<std::size_t>(4), "line count with mixed endings");
    for (std::size_t i = 0; i < 4; ++i) {
        RequireEqual(lines[i].number, i + 1, "line number");
        RequireEqual(lines[i].text, std::string(1, static_cast<char>('a' + i)), "line text");
    }

    // Blank lines are returned (as empty views) so that numbering stays exact.
    lines = collect("a\n\n\nb");
    RequireEqual(lines.size(), static_cast<std::size_t>(4), "blank lines count");
    RequireEqual(lines[3].number, static_cast<std::size_t>(4), "line after two blank lines");

    // A final newline does not add a line; an empty text has none; "\n" is one blank line.
    RequireEqual(collect("a\n").size(), static_cast<std::size_t>(1), "trailing newline");
    RequireEqual(collect("").size(), static_cast<std::size_t>(0), "empty text");
    RequireEqual(collect("\n").size(), static_cast<std::size_t>(1), "single newline");
    RequireEqual(collect("\r\n\r\n").size(), static_cast<std::size_t>(2), "CRLF is one terminator");

    // A UTF-8 byte order mark at the very start is skipped, anywhere else it is data.
    lines = collect("\xEF\xBB\xBFv 1 2 3\n\xEF\xBB\xBFv");
    RequireEqual(lines[0].text, std::string("v 1 2 3"), "BOM skipped");
    RequireEqual(lines[1].text, std::string("\xEF\xBB\xBFv"), "BOM in the middle is kept");

    // Comments run to the end of the physical line.
    lines = collect("v 1 # trailing\n# whole line\nv 2");
    RequireEqual(lines[0].text, std::string("v 1 "), "trailing comment removed");
    RequireEqual(lines[1].text, std::string(), "comment-only line is empty");
    RequireEqual(lines[2].text, std::string("v 2"), "line after a comment");
}

HOLLOW_TEST(TextScan_LineReaderJoinsBackslashContinuations) {
    const auto collect = [](std::string_view text) {
        textscan::LineReader reader(text);
        std::vector<std::pair<std::size_t, std::string>> lines;
        std::string_view line;
        std::size_t number = 0;
        while (reader.Next(line, number)) {
            lines.emplace_back(number, std::string(line));
        }
        return lines;
    };
    const auto tokens = [](const std::string& line) {
        std::vector<std::string_view> result;
        textscan::Tokenize(line, result);
        return result.size();
    };

    auto lines = collect("v 1 2 \\\n3\nv 4");
    RequireEqual(lines.size(), static_cast<std::size_t>(2), "continuation merges two physical lines");
    RequireEqual(lines[0].first, static_cast<std::size_t>(1), "a merged line is numbered by its first line");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(4), "v 1 2 3 has four tokens");
    RequireEqual(lines[1].first, static_cast<std::size_t>(3), "the next line keeps its physical number");

    lines = collect("1 \\\n2 \\\n3");
    RequireEqual(lines.size(), static_cast<std::size_t>(1), "chained continuations");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(3), "three tokens");

    lines = collect("a \\  \t\nb");
    RequireEqual(lines.size(), static_cast<std::size_t>(1), "blanks after the backslash are tolerated");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(2), "a b");

    lines = collect("a \\\r\nb");
    RequireEqual(lines.size(), static_cast<std::size_t>(1), "continuation across CRLF");

    // The backslash may touch the text before it. The two physical lines are still separated by a
    // blank, so "a\" newline "b" is the two tokens "a b" and never the single token "ab".
    lines = collect("a\\\nb");
    RequireEqual(lines.size(), static_cast<std::size_t>(1), "continuation right after a token");
    RequireEqual(lines[0].second, std::string("a b"), "the pieces are joined by one blank");
    lines = collect("v 1 2\\\n3\\\n4");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(5), "chained continuations without blanks");

    // A comment never continues, even if it ends in a backslash.
    lines = collect("a # c \\\nb");
    RequireEqual(lines.size(), static_cast<std::size_t>(2), "a comment ending in a backslash does not join");

    // A backslash at the very end of the text joins nothing.
    lines = collect("a \\");
    RequireEqual(lines.size(), static_cast<std::size_t>(1), "trailing backslash");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(1), "only a");

    // A backslash in the middle of a line is ordinary text.
    lines = collect("a\\b c");
    RequireEqual(tokens(lines[0].second), static_cast<std::size_t>(2), "inner backslash");
}

HOLLOW_TEST(TextScan_TokenizerAndRestOfLine) {
    std::vector<std::string_view> tokens;
    const std::string line = "  usemtl\t Stone   wall  ";
    textscan::Tokenize(line, tokens);
    RequireEqual(tokens.size(), static_cast<std::size_t>(3), "token count");
    RequireEqual(std::string(tokens[0]), std::string("usemtl"), "keyword");
    RequireEqual(std::string(textscan::RestOfLine(line, tokens)), std::string("Stone   wall"),
        "the rest of the line keeps inner spacing and drops the outer blanks");
    textscan::Tokenize("   \t ", tokens);
    Require(tokens.empty(), "a blank line has no tokens");
    textscan::Tokenize("", tokens);
    Require(tokens.empty(), "an empty line has no tokens");
    RequireEqual(std::string(textscan::TrimBlanks(" \t x y \v\f")), std::string("x y"), "TrimBlanks");
    RequireEqual(textscan::FindNul(std::string_view("ab\0cd", 5)), static_cast<std::size_t>(2), "FindNul");
    RequireEqual(textscan::FindNul("abcd"), std::string_view::npos, "no NUL");
}

HOLLOW_TEST(TextScan_NumbersAreParsedStrictly) {
    float value = -1.0f;
    for (const auto& [text, expected] : std::vector<std::pair<std::string, float>>{
             {"0", 0.0f}, {"1", 1.0f}, {"-1", -1.0f}, {"+1", 1.0f}, {".5", 0.5f}, {"-.5", -0.5f}, {"2.", 2.0f},
             {"3e-2", 0.03f}, {"1E3", 1000.0f}, {"-1.25e+1", -12.5f}, {"0.000001", 0.000001f}, {"007", 7.0f}}) {
        Require(textscan::ParseFloat(text, value), "'" + text + "' is a valid float");
        RequireNear(value, expected, 1.0e-6 * std::max(1.0f, std::abs(expected)), "value of '" + text + "'");
    }
    for (const std::string text : {"", "+", "-", ".", "e5", "1e", "+-1", "++1", "--1", "nan", "NaN", "inf", "-inf", "Infinity",
             "1e999", "-1e999", "0x10", "1.2.3", "1,5", "1 ", " 1", "1f", "1_000", "\xEF\xBC\x91", "1/2"}) {
        value = 42.0f;
        Require(!textscan::ParseFloat(text, value), "'" + text + "' is not a valid finite float");
        RequireEqual(value, 42.0f, "a failed parse leaves the output untouched");
    }

    long long integer = 0;
    for (const auto& [text, expected] : std::vector<std::pair<std::string, long long>>{
             {"0", 0}, {"7", 7}, {"-7", -7}, {"9223372036854775807", std::numeric_limits<long long>::max()},
             {"-9223372036854775808", std::numeric_limits<long long>::min()}}) {
        Require(textscan::ParseInteger(text, integer), "'" + text + "' is a valid integer");
        RequireEqual(integer, expected, "value of '" + text + "'");
    }
    for (const std::string text : {"", "-", "+3", "1.0", "1e3", "0x1", "9223372036854775808", "-9223372036854775809", "1 ",
             "99999999999999999999", "\xEF\xBC\x91"}) {
        Require(!textscan::ParseInteger(text, integer), "'" + text + "' is not a valid integer");
    }
}

// ------------------------------------------------------------------- mesh data --------------

HOLLOW_TEST(MeshData_ValidationNamesTheFirstProblem) {
    const auto valid = []() {
        MeshData mesh;
        mesh.vertices = {ColoredVertex({0, 0, 0}, {1, 1, 1, 1}, {0, 0}, {0, 0, -1}),
            ColoredVertex({1, 0, 0}, {1, 1, 1, 1}, {1, 0}, {0, 0, -1}),
            ColoredVertex({0, 1, 0}, {1, 1, 1, 1}, {0, 1}, {0, 0, -1})};
        mesh.indices = {0, 1, 2};
        return mesh;
    };
    RequireOk(ValidateMeshData(valid()));

    MeshData mesh = valid();
    mesh.vertices.clear();
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "no vertices");

    mesh = valid();
    mesh.indices.clear();
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "no indices");

    mesh = valid();
    mesh.indices = {0, 1};
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "not a multiple of three");

    mesh = valid();
    mesh.indices = {0, 1, 2, 0, 2, 7};
    RequireError(ValidateMeshData(mesh), ErrorCode::OutOfRange, "index 5 has the value 7");

    mesh = valid();
    mesh.indices = {0, 1, 3};
    RequireError(ValidateMeshData(mesh), ErrorCode::OutOfRange, "only 3 vertices");

    mesh = valid();
    mesh.indices = {0, 1, 0xFFFFFFFFu};
    RequireError(ValidateMeshData(mesh), ErrorCode::OutOfRange, "4294967295");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    mesh = valid();
    mesh.vertices[1].position[2] = nan;
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "vertex 1 has a non-finite position");
    mesh = valid();
    mesh.vertices[2].position[0] = -inf;
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "vertex 2 has a non-finite position");
    mesh = valid();
    mesh.vertices[0].uv[1] = inf;
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "vertex 0 has non-finite texture coordinates");
    mesh = valid();
    mesh.vertices[0].color[3] = nan;
    RequireError(ValidateMeshData(mesh), ErrorCode::CorruptData, "vertex 0 has a non-finite color");

    // Normals are deliberately not validated: zero or non-finite ones render with the flat normal.
    mesh = valid();
    mesh.vertices[0].normal = {0.0f, 0.0f, 0.0f};
    mesh.vertices[1].normal = {nan, 0.0f, 0.0f};
    RequireOk(ValidateMeshData(mesh));

    // Size limits are reported as resource limits, before the (long) index scan. Exactly at the
    // vertex limit is fine (the added vertices are all zero, which is valid), one more is not.
    mesh = valid();
    mesh.vertices.resize(kMaxMeshVertices);
    RequireOk(ValidateMeshData(mesh));
    mesh = valid();
    mesh.vertices.resize(kMaxMeshVertices + 1);
    RequireError(ValidateMeshData(mesh), ErrorCode::ResourceLimit, "more than the limit");
    mesh = valid();
    mesh.indices.assign(kMaxMeshIndices + 3, 0);
    RequireError(ValidateMeshData(mesh), ErrorCode::ResourceLimit, "more than the limit");
    // Exactly at the index limit is fine (all indices valid, multiple of three).
    mesh = valid();
    mesh.indices.assign(kMaxMeshIndices, 2);
    RequireOk(ValidateMeshData(mesh));
}

HOLLOW_TEST(MeshData_BoundsCoverEveryVertexAndUnionIsTight) {
    MeshData mesh;
    mesh.vertices = {ColoredVertex({-1.0f, 2.0f, 3.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}),
        ColoredVertex({4.0f, -5.0f, 0.5f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0}),
        ColoredVertex({0.0f, 0.0f, -6.0f}, {1, 1, 1, 1}, {0, 0}, {0, 1, 0})};
    const MeshBounds bounds = ComputeBounds(mesh.vertices);
    RequireEqual(bounds.min.x, -1.0f, "min x");
    RequireEqual(bounds.min.y, -5.0f, "min y");
    RequireEqual(bounds.min.z, -6.0f, "min z");
    RequireEqual(bounds.max.x, 4.0f, "max x");
    RequireEqual(bounds.max.y, 2.0f, "max y");
    RequireEqual(bounds.max.z, 3.0f, "max z");

    const MeshBounds empty = ComputeBounds({});
    RequireEqual(empty.min.x, 0.0f, "empty bounds min");
    RequireEqual(empty.max.z, 0.0f, "empty bounds max");

    const MeshBounds other{{-10.0f, 0.0f, 1.0f}, {0.0f, 9.0f, 2.0f}};
    const MeshBounds joined = Union(bounds, other);
    RequireEqual(joined.min.x, -10.0f, "union min x");
    RequireEqual(joined.min.y, -5.0f, "union min y");
    RequireEqual(joined.min.z, -6.0f, "union min z");
    RequireEqual(joined.max.x, 4.0f, "union max x");
    RequireEqual(joined.max.y, 9.0f, "union max y");
    RequireEqual(joined.max.z, 3.0f, "union max z");
}

HOLLOW_TEST(MeshData_BoxHasExactGeometryUprightUvsAndOutwardNormals) {
    auto box = MakeBoxMeshData({-1.0f, 0.0f, 2.0f}, {3.0f, 4.0f, 8.0f});
    const MeshData& mesh = RequireValue(box);
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(24), "four vertices per face");
    RequireEqual(mesh.indices.size(), static_cast<std::size_t>(36), "two triangles per face");
    RequireOk(ValidateMeshData(mesh));

    const MeshBounds bounds = ComputeBounds(mesh.vertices);
    RequireEqual(bounds.min.x, -1.0f, "min x");
    RequireEqual(bounds.min.y, 0.0f, "min y");
    RequireEqual(bounds.min.z, 2.0f, "min z");
    RequireEqual(bounds.max.x, 3.0f, "max x");
    RequireEqual(bounds.max.y, 4.0f, "max y");
    RequireEqual(bounds.max.z, 8.0f, "max z");

    // Winding and normals agree, and the normal points away from the box center on every face.
    RequireNormalsAgreeWithWinding(mesh, "box");
    const Vec center{1.0, 2.0, 5.0};
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        const Vec a = PositionOf(mesh.vertices[mesh.indices[t * 3]]);
        Require(Dot(FrontNormal(mesh, t), Sub(a, center)) > 0.0, "triangle " + std::to_string(t) + " faces outward");
    }
    // Each face is one square of texture: its four corners are exactly (0,0), (1,0), (1,1), (0,1).
    for (std::size_t face = 0; face < 6; ++face) {
        RequireEqual(mesh.vertices[face * 4 + 0].uv, (std::array<float, 2>{0.0f, 0.0f}), "top-left uv");
        RequireEqual(mesh.vertices[face * 4 + 1].uv, (std::array<float, 2>{1.0f, 0.0f}), "top-right uv");
        RequireEqual(mesh.vertices[face * 4 + 2].uv, (std::array<float, 2>{1.0f, 1.0f}), "bottom-right uv");
        RequireEqual(mesh.vertices[face * 4 + 3].uv, (std::array<float, 2>{0.0f, 1.0f}), "bottom-left uv");
    }
    // The front face (-Z) shows the texture upright: its top-left corner is at -X, high Y.
    RequireEqual(mesh.vertices[0].position, (std::array<float, 3>{-1.0f, 4.0f, 2.0f}), "front top-left corner");
    RequireEqual(mesh.vertices[2].position, (std::array<float, 3>{3.0f, 0.0f, 2.0f}), "front bottom-right corner");

    RequireError(MakeBoxMeshData({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 1.0f}), ErrorCode::InvalidArgument, "min < max");
    RequireError(MakeBoxMeshData({0.0f, 2.0f, 0.0f}, {1.0f, 1.0f, 1.0f}), ErrorCode::InvalidArgument, "min < max");
    RequireError(MakeBoxMeshData({0.0f, 0.0f, 0.0f}, {1.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f}),
        ErrorCode::InvalidArgument, "finite");
    // The widest possible box still builds with finite corners.
    const float largest = std::numeric_limits<float>::max();
    const MeshData huge = RequireValue(MakeBoxMeshData({-largest, 0.0f, 0.0f}, {largest, 1.0f, 1.0f}));
    RequireOk(ValidateMeshData(huge));
}

// ---------------------------------------------------------------------- OBJ parser ----------

namespace {

const ColoredVertex& VertexAt(const MeshData& mesh, std::array<float, 3> position) {
    for (const ColoredVertex& vertex : mesh.vertices) {
        if (vertex.position == position) {
            return vertex;
        }
    }
    throw TestFailure("no vertex at (" + std::to_string(position[0]) + "," + std::to_string(position[1]) + ","
        + std::to_string(position[2]) + ")");
}

// A parse that must fail: returns the error text for further checks and requires that the message
// names the statement's line.
Error ParseFails(std::string_view text, ErrorCode code, std::string_view needle, const ObjOptions& options = {},
        std::source_location location = std::source_location::current()) {
    auto result = ParseObj(text, options);
    RequireError(result, code, needle, location);
    return result.GetError();
}

} // namespace

HOLLOW_TEST(Obj_ParsesAPositionOnlyTriangleIntoTheEngineConvention) {
    const ObjModel model = Parse(kTriangle);
    const ObjPart& part = OnlyPart(model);
    RequireEqual(part.name, std::string(), "no object name");
    RequireEqual(part.materialName, std::string(), "no material name");
    RequireEqual(part.mesh.vertices.size(), static_cast<std::size_t>(3), "three vertices");
    RequireEqual(part.mesh.TriangleCount(), static_cast<std::size_t>(1), "one triangle");
    RequireOk(ValidateMeshData(part.mesh));

    // The file's counter-clockwise triangle (seen from +Z) becomes the engine's clockwise one
    // (seen from -Z): same corners, reversed order, normal toward -Z.
    Require(HasTriangle(part.mesh, Tri({0, 0, 0}, {0, 1, 0}, {1, 0, 0})), "reversed winding");
    Require(!HasTriangle(part.mesh, Tri({0, 0, 0}, {1, 0, 0}, {0, 1, 0})), "the file's order is not kept");
    for (const ColoredVertex& vertex : part.mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "generated flat normal faces -Z");
        RequireEqual(vertex.uv, (std::array<float, 2>{0.0f, 0.0f}), "missing texture coordinates are (0, 0)");
        RequireEqual(vertex.color, (std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}), "white vertex color");
    }
    RequireNormalsAgreeWithWinding(part.mesh, "triangle");

    RequireEqual(model.stats.lines, static_cast<std::size_t>(4), "lines");
    RequireEqual(model.stats.positions, static_cast<std::size_t>(3), "positions");
    RequireEqual(model.stats.texCoords, static_cast<std::size_t>(0), "texture coordinates");
    RequireEqual(model.stats.normals, static_cast<std::size_t>(0), "normals");
    RequireEqual(model.stats.faces, static_cast<std::size_t>(1), "faces");
    RequireEqual(model.stats.triangles, static_cast<std::size_t>(1), "triangles");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(0), "degenerate triangles");
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(3), "generated normals");
    RequireEqual(model.stats.defaultedTexCoords, static_cast<std::size_t>(3), "defaulted texture coordinates");
    Require(model.materialLibraries.empty(), "no material libraries");
    RequireWarning(model.warnings, "Flat normals were generated for 3 face corners");
    RequireWarning(model.warnings, "without texture coordinates received (0, 0)");
    RequireEqual(model.warnings.size(), static_cast<std::size_t>(2), "nothing else to report");
}

HOLLOW_TEST(Obj_ConvertsHandednessWindingTextureOrientationAndExplicitNormals) {
    const ObjModel model = Parse(
        "v 0 0 -1\n"
        "v 2 0 -1\n"
        "v 0 3 -2\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 0 1\n"
        "vn 0 0 5\n"      // not unit length: normalized on import
        "f 1/1/1 2/2/1 3/3/1\n");
    const MeshData& mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(1), "one triangle");
    // Z is negated (right-handed file -> left-handed engine): "forward" -Z in the file is +Z here.
    const ColoredVertex& origin = VertexAt(mesh, {0, 0, 1});
    const ColoredVertex& right = VertexAt(mesh, {2, 0, 1});
    const ColoredVertex& top = VertexAt(mesh, {0, 3, 2});
    // v' = 1 - v: the OBJ origin is the bottom-left of the image, the engine's the top-left.
    RequireEqual(origin.uv, (std::array<float, 2>{0.0f, 1.0f}), "uv of vt (0, 0)");
    RequireEqual(right.uv, (std::array<float, 2>{1.0f, 1.0f}), "uv of vt (1, 0)");
    RequireEqual(top.uv, (std::array<float, 2>{0.0f, 0.0f}), "uv of vt (0, 1)");
    // The normal is converted like a position and normalized.
    for (const ColoredVertex& vertex : mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "normal (0, 0, 5) becomes (0, 0, -1)");
    }
    Require(HasTriangle(mesh, Tri({0, 0, 1}, {0, 3, 2}, {2, 0, 1})), "corners in reversed order");
    RequireNormalsAgreeWithWinding(mesh, "converted triangle");
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(0), "no generated normals");
    RequireEqual(model.stats.defaultedTexCoords, static_cast<std::size_t>(0), "no defaulted texture coordinates");
    RequireNoWarnings(model.warnings);
}

HOLLOW_TEST(Obj_ConvertedModelsAreNotMirrored) {
    // An asymmetric solid - a wedge with its right-angle edge on the left and a notch toward the
    // viewer - keeps its left/right and front/back sides: only the coordinate system changes.
    // File convention: +X right, +Y up, the viewer looks toward -Z, so a point with a smaller Z is
    // farther away. In the engine the viewer looks toward +Z, so the far point must get the larger Z.
    const ObjModel model = Parse(
        "v 0 0 0\n"
        "v 4 0 0\n"
        "v 0 2 0\n"
        "v 0 0 -3\n"   // far corner (behind the plane of the first three)
        "f 1 2 3\n"    // front, counter-clockwise from +Z
        "f 1 3 4\n"    // left side, counter-clockwise seen from -X
        "f 1 4 2\n"    // bottom, counter-clockwise seen from -Y
        "f 2 4 3\n");  // slanted face, counter-clockwise seen from outside
    const MeshData& mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(4), "four faces");
    RequireEqual(VertexAt(mesh, {0, 0, 3}).position[2], 3.0f, "the far corner has Z +3");
    RequireEqual(VertexAt(mesh, {4, 0, 0}).position[0], 4.0f, "right stays right");
    RequireEqual(VertexAt(mesh, {0, 2, 0}).position[1], 2.0f, "up stays up");
    // Every face's flat normal must point away from the solid's centroid: nothing is inside out.
    const Vec centroid{1.0, 0.5, 0.75};
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        const Vec a = PositionOf(mesh.vertices[mesh.indices[t * 3]]);
        Require(Dot(FrontNormal(mesh, t), Sub(a, centroid)) > 0.0,
            "face " + std::to_string(t) + " points away from the inside of the solid");
    }
    RequireNormalsAgreeWithWinding(mesh, "wedge");
}

HOLLOW_TEST(Obj_TriangulatesPolygonsAsAFanKeepingTheirOrientation) {
    // Quad: two triangles; the fan starts at the first corner.
    ObjModel model = Parse("v -1 -1 0\nv 1 -1 0\nv 1 1 0\nv -1 1 0\nf 1 2 3 4\n");
    MeshData mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(2), "a quad makes two triangles");
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(4), "four shared vertices");
    Require(HasTriangle(mesh, Tri({-1, -1, 0}, {1, 1, 0}, {1, -1, 0})), "first triangle of the fan");
    Require(HasTriangle(mesh, Tri({-1, -1, 0}, {-1, 1, 0}, {1, 1, 0})), "second triangle of the fan");
    RequireNormalsAgreeWithWinding(mesh, "quad");
    RequireEqual(model.stats.faces, static_cast<std::size_t>(1), "one face statement");
    RequireEqual(model.stats.triangles, static_cast<std::size_t>(2), "two triangles");
    Require(!HasWarning(model.warnings, "concave"), "a convex quad is not reported");

    // Convex pentagon: n - 2 triangles, all facing the same way, no concavity warning.
    model = Parse("v 0 0 0\nv 2 0 0\nv 3 1 0\nv 1 2 0\nv -1 1 0\nf 1 2 3 4 5\n");
    mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(3), "a pentagon makes three triangles");
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(5), "five vertices");
    RequireNormalsAgreeWithWinding(mesh, "pentagon");
    Require(!HasWarning(model.warnings, "concave"), "a convex polygon is not reported");

    // A polygon with many corners (a circle of 100 points) makes 98 triangles.
    std::string circle;
    std::string face = "f";
    for (int i = 0; i < 100; ++i) {
        const double angle = 6.283185307179586 * i / 100.0;
        circle += "v " + std::to_string(std::cos(angle)) + " " + std::to_string(std::sin(angle)) + " 0\n";
        face += " " + std::to_string(i + 1);
    }
    model = Parse(circle + face + "\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(98), "100 corners make 98 triangles");
    RequireNormalsAgreeWithWinding(OnlyPart(model).mesh, "circle");
}

HOLLOW_TEST(Obj_AcceptsEveryCornerForm) {
    const ObjModel model = Parse(
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "vt 0.25 0.75\n"
        "vn 0 0 1\n"
        "f 1 2 3\n"                  // v
        "f 1/1 2/1 3/1\n"            // v/vt
        "f 1//1 2//1 3//1\n"         // v//vn
        "f 1/1/1 2/1/1 3/1/1\n");    // v/vt/vn
    const MeshData& mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(4), "four faces");
    // Two distinct looks per position: no texture coordinate (0, 0) and the real one (0.25, 0.25);
    // the explicit normal equals the generated flat one, so those corners are identical.
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(6), "3 positions x 2 texture coordinates");
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(6), "faces without vn");
    RequireEqual(model.stats.defaultedTexCoords, static_cast<std::size_t>(6), "faces without vt");
    std::size_t withUv = 0;
    for (const ColoredVertex& vertex : mesh.vertices) {
        if (vertex.uv == std::array<float, 2>{0.25f, 0.25f}) {
            ++withUv;
        } else {
            RequireEqual(vertex.uv, (std::array<float, 2>{0.0f, 0.0f}), "the other vertices have no uv");
        }
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "normal");
    }
    RequireEqual(withUv, static_cast<std::size_t>(3), "three vertices carry the texture coordinate");
}

HOLLOW_TEST(Obj_NegativeIndicesCountBackFromTheLatestElement) {
    const std::string attributes = "vt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n";
    const ObjModel absolute = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\n" + attributes + "f 1/1/1 2/2/1 3/3/1\n");
    const ObjModel relative = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\n" + attributes + "f -3/-3/-1 -2/-2/-1 -1/-1/-1\n");
    const ObjModel mixed = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\n" + attributes + "f 1/-3/1 -2/2/-1 3/-1/1\n");
    Require(SameMesh(OnlyPart(absolute).mesh, OnlyPart(relative).mesh), "relative indices equal absolute ones");
    Require(SameMesh(OnlyPart(absolute).mesh, OnlyPart(mixed).mesh), "mixed indices equal absolute ones");

    // -1 is the latest element defined *so far*: later definitions do not move it.
    const ObjModel early = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 9 9 9\nf -4 -3 -2\n");
    Require(HasTriangle(OnlyPart(early).mesh, Tri({0, 0, 0}, {0, 1, 0}, {1, 0, 0})), "the first three positions");
    RequireEqual(OnlyPart(early).mesh.vertices.size(), static_cast<std::size_t>(3), "the unused position makes no vertex");

    // After more definitions the same relative numbers name different elements.
    const ObjModel later = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nf -3 -2 -1\nv 0 0 -1\nv 1 0 -1\nv 0 1 -1\nf -3 -2 -1\n");
    RequireEqual(OnlyPart(later).mesh.TriangleCount(), static_cast<std::size_t>(2), "two faces");
    Require(HasTriangle(OnlyPart(later).mesh, Tri({0, 0, 1}, {0, 1, 1}, {1, 0, 1})), "second face uses the new positions");
}

HOLLOW_TEST(Obj_RejectsBadIndicesAndNamesTheLine) {
    const std::string three = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
    const auto fails = [&](const std::string& tail, std::initializer_list<std::string_view> needles) {
        auto result = ParseObj(three + tail);
        Require(!result.HasValue(), "'" + tail + "' must be rejected");
        RequireEqual(result.GetError().code, ErrorCode::CorruptData, "error code for '" + tail + "'");
        for (const std::string_view needle : needles) {
            Require(result.GetError().message.find(needle) != std::string::npos,
                "the message for '" + tail + "' mentions '" + std::string(needle) + "': " + result.GetError().message);
        }
    };
    fails("f 1 2 4\n", {"OBJ line 4", "position index 4", "out of range", "3 positions are defined"});
    fails("f 0 1 2\n", {"OBJ line 4", "position index 0", "start at 1"});
    fails("f -4 1 2\n", {"OBJ line 4", "position index -4", "out of range"});
    fails("f 1 2 -9223372036854775808\n", {"position index -9223372036854775808", "out of range"});
    fails("vt 0 0\nf 1/2 2/1 3/1\n", {"OBJ line 5", "texture coordinate index 2", "1 texture coordinate is defined"});
    fails("vt 0 0\nf 1/0 2/1 3/1\n", {"OBJ line 5", "texture coordinate index 0"});
    fails("f 1//1 2//1 3//1\n", {"OBJ line 4", "normal index 1", "0 normals are defined"});
    fails("vn 0 0 1\nf 1//-2 2//1 3//1\n", {"OBJ line 5", "normal index -2"});
    fails("f 1 2 99999999999999999999\n", {"OBJ line 4", "malformed face corner"});
    // A face may only use what is defined before it.
    const auto early = ParseObj("v 0 0 0\nv 1 0 0\nf 1 2 3\nv 0 1 0\n");
    RequireError(early, ErrorCode::CorruptData, "OBJ line 3");
    RequireError(early, ErrorCode::CorruptData, "2 positions are defined at this point");
}

HOLLOW_TEST(Obj_RejectsMalformedStatementsAtTheirLine) {
    const std::string prefix = "v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvn 0 0 1\n";
    struct Case {
        std::string statement;
        std::string needle;
    };
    const std::vector<Case> cases{
        {"v 1 2", "needs 3 numbers"},
        {"v", "needs 3 numbers"},
        {"v 1 2 3 4 5", "needs 3 numbers"},
        {"v 1 2 3 4 5 6 7", "needs 3 numbers"},
        {"v 1 2 abc", "'abc' is not a finite number"},
        {"v 1 2 nan", "'nan' is not a finite number"},
        {"v 1 inf 3", "'inf' is not a finite number"},
        {"v 1 2 1e999", "'1e999' is not a finite number"},
        {"v 1 2 0x10", "'0x10' is not a finite number"},
        {"v 1,5 2 3", "'1,5' is not a finite number"},
        {"vt", "needs 1 to 3 numbers"},
        {"vt 1 2 3 4", "needs 1 to 3 numbers"},
        {"vt 1 x", "'x' is not a finite number"},
        {"vn 1 2", "needs 3 numbers"},
        {"vn 1 2 3 4", "needs 3 numbers"},
        {"vn 1 2 -nan", "is not a finite number"},
        {"f 1 2", "at least 3 corners"},
        {"f", "at least 3 corners"},
        {"f 1/1/1/1 2 3", "malformed face corner '1/1/1/1'"},
        {"f 1/ 2 3", "malformed face corner '1/'"},
        {"f 1// 2 3", "malformed face corner '1//'"},
        {"f 1/2/ 2 3", "malformed face corner '1/2/'"},
        {"f 1/2/3/ 2 3", "malformed face corner '1/2/3/'"},
        {"f 1///1 2 3", "malformed face corner '1///1'"},
        {"f //1 2 3", "malformed face corner '//1'"},
        {"f /1/1 2 3", "malformed face corner '/1/1'"},
        {"f a b c", "malformed face corner 'a'"},
        {"f 1.5 2 3", "malformed face corner '1.5'"},
        {"f 1/x 2 3", "malformed face corner '1/x'"},
        {"f 1/1/x 2 3", "malformed face corner '1/1/x'"},
        {"f +1 2 3", "malformed face corner '+1'"},
    };
    for (const Case& test : cases) {
        auto result = ParseObj(prefix + test.statement + "\nf 1 2 3\n");
        Require(!result.HasValue(), "'" + test.statement + "' must be rejected");
        const Error& error = result.GetError();
        RequireEqual(error.code, ErrorCode::CorruptData, "error code for '" + test.statement + "'");
        Require(error.message.find("OBJ line 6:") != std::string::npos,
            "the message for '" + test.statement + "' names line 6: " + error.message);
        Require(error.message.find(test.needle) != std::string::npos,
            "the message for '" + test.statement + "' mentions '" + test.needle + "': " + error.message);
    }
    // The statement may be preceded by blank and comment lines: the number is the physical line.
    ParseFails("# header\n\n\nv 1 2\n", ErrorCode::CorruptData, "OBJ line 4");
    // ... and a continued statement is numbered by its first physical line.
    ParseFails("v 0 0 0\nv 1 \\\n 2 \\\n x\n", ErrorCode::CorruptData, "OBJ line 2");
}

HOLLOW_TEST(Obj_ToleratesEveryTextLayoutOfTheSameModel) {
    const MeshData baseline = OnlyPart(Parse(kTriangle)).mesh;
    const auto same = [&](const std::string& text, std::string_view label) {
        const ObjModel model = Parse(text);
        Require(SameMesh(baseline, OnlyPart(model).mesh), std::string(label) + " parses to the same mesh");
    };
    same("v 0 0 0\r\nv 1 0 0\r\nv 0 1 0\r\nf 1 2 3\r\n", "CRLF");
    same("v 0 0 0\rv 1 0 0\rv 0 1 0\rf 1 2 3\r", "CR only");
    same("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3", "no final newline");
    same("  v\t0   0\t\t0  \n\tv 1 0 0\nv 0 1 0 \n f 1  2 \t3\n", "tabs and spaces");
    same("# a model\nv 0 0 0 # origin\n\n\nv 1 0 0\n# comment\nv 0 1 0\n\nf 1 2 3 # done\n", "comments and blank lines");
    same("\xEF\xBB\xBFv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", "UTF-8 byte order mark");
    same("v 0 0 \\\n0\nv 1 0 0\nv 0 1 0\nf 1 \\\n2 \\\n3\n", "line continuations");
    same("v 0 0\\\n0\nv 1 0 0\nv 0 1 0\nf 1\\\n2\\\n3\n", "line continuations touching the text");
    same("v +0 0.0 -0\nv 1.0 0 0e0\nv 0 +1 0\nf 1 2 3\n", "alternative number spellings");
    same("v 0 0 0\nv 1 0 0\nv 0 1 0\no\ng\ns off\nusemtl\nf 1 2 3\n", "empty object, group and usemtl statements");

    // Keywords are case sensitive: "V" and "F" are unknown statements, not geometry.
    const auto upper = ParseObj("V 0 0 0\nV 1 0 0\nV 0 1 0\nF 1 2 3\n");
    RequireError(upper, ErrorCode::CorruptData, "no renderable triangle");
}

HOLLOW_TEST(Obj_GroupsFacesIntoPartsByObjectAndMaterial) {
    const std::string positions = "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 2 0 0\nv 3 0 0\nv 2 1 0\nv 4 0 0\nv 5 0 0\nv 4 1 0\n";
    // The third group returns to the first one's name and material: its face joins the first part.
    ObjModel model = Parse(positions
        + "o first\nusemtl red\nf 1 2 3\no second\nusemtl blue\nf 4 5 6\no first\nusemtl red\nf 7 8 9\n");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(2), "two parts");
    RequireEqual(model.parts[0].name, std::string("first"), "first part name");
    RequireEqual(model.parts[0].materialName, std::string("red"), "first part material");
    RequireEqual(model.parts[0].mesh.TriangleCount(), static_cast<std::size_t>(2), "faces 1 and 3");
    RequireEqual(model.parts[1].name, std::string("second"), "second part name");
    RequireEqual(model.parts[1].materialName, std::string("blue"), "second part material");
    RequireEqual(model.parts[1].mesh.TriangleCount(), static_cast<std::size_t>(1), "face 2");
    for (const ObjPart& part : model.parts) {
        RequireOk(ValidateMeshData(part.mesh));
    }

    // The same name with another material is another part.
    model = Parse(positions + "o box\nusemtl red\nf 1 2 3\nusemtl blue\nf 4 5 6\n");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(2), "material change splits the part");
    RequireEqual(model.parts[0].name, std::string("box"), "same object name");
    RequireEqual(model.parts[1].name, std::string("box"), "same object name");

    // Faces before any "o"/"g" form the unnamed part; "g" names may hold several words; "o" and "g"
    // are interchangeable.
    model = Parse(positions + "f 1 2 3\ng arm left\nf 4 5 6\no arm left\nf 7 8 9\n");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(2), "unnamed part plus 'arm left'");
    RequireEqual(model.parts[0].name, std::string(), "unnamed part first");
    RequireEqual(model.parts[1].name, std::string("arm left"), "group name keeps its words");
    RequireEqual(model.parts[1].mesh.TriangleCount(), static_cast<std::size_t>(2), "g and o with one name are one part");

    // An object without faces creates no part; one whose faces all vanish is dropped and reported.
    model = Parse(positions + "o empty\no flat\nf 1 1 2\no real\nf 4 5 6\n");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "only the real part remains");
    RequireEqual(model.parts[0].name, std::string("real"), "real part");
    RequireWarning(model.warnings, "1 part without any usable triangle was dropped");

    // Material names keep their inner spaces.
    model = Parse(positions + "usemtl  Wet   stone \nf 1 2 3\n");
    RequireEqual(model.parts[0].materialName, std::string("Wet stone"), "tokens are re-joined with single spaces");
}

HOLLOW_TEST(Obj_StoresIdenticalVerticesOncePerPart) {
    const std::string quadPositions = "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvt 1 1\nvn 0 0 1\nvn 0 1 0\n";
    // Two triangles sharing an edge with identical corner data share those two vertices.
    ObjModel model = Parse(quadPositions + "f 1/1/1 2/2/1 3/3/1\nf 2/2/1 4/4/1 3/3/1\n");
    RequireEqual(OnlyPart(model).mesh.vertices.size(), static_cast<std::size_t>(4), "4 unique corners");
    RequireEqual(OnlyPart(model).mesh.indices.size(), static_cast<std::size_t>(6), "6 indices");
    // The same position with another normal, or another texture coordinate, is another vertex.
    model = Parse(quadPositions + "f 1/1/1 2/2/1 3/3/1\nf 2/2/2 4/4/2 3/3/2\n");
    RequireEqual(OnlyPart(model).mesh.vertices.size(), static_cast<std::size_t>(6), "normals differ");
    model = Parse(quadPositions + "f 1/1/1 2/2/1 3/3/1\nf 2/1/1 4/4/1 3/3/1\n");
    RequireEqual(OnlyPart(model).mesh.vertices.size(), static_cast<std::size_t>(5),
        "texture coordinates differ for one corner; the other shared corner is stored once");
    // -0 and +0 are the same vertex.
    model = Parse("v 0 0 0\nv -0 0 0\nv 1 0 0\nv 0 1 0\nf 1 3 4\nf 2 3 4\n");
    RequireEqual(OnlyPart(model).mesh.vertices.size(), static_cast<std::size_t>(3), "negative zero merges");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(2), "both faces are kept");
    // Parts are independent: the same corners in two parts are stored twice.
    model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\no a\nf 1 2 3\no b\nf 1 2 3\n");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(2), "two parts");
    RequireEqual(model.parts[0].mesh.vertices.size() + model.parts[1].mesh.vertices.size(), static_cast<std::size_t>(6),
        "each part owns its vertices");
}

HOLLOW_TEST(Obj_GeneratesFlatNormalsAndNormalizesGivenOnes) {
    // A tilted triangle without normals: the generated normal is the unit normal on the front side.
    ObjModel model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 1\nf 1 2 3\n");
    const MeshData& tilted = OnlyPart(model).mesh;
    const float root = static_cast<float>(std::sqrt(0.5));
    for (const ColoredVertex& vertex : tilted.vertices) {
        RequireNear(vertex.normal[0], 0.0, 1.0e-6, "normal x");
        RequireNear(vertex.normal[1], -root, 1.0e-6, "normal y");
        RequireNear(vertex.normal[2], -root, 1.0e-6, "normal z (the file's +Z side is -Z here)");
    }
    RequireNormalsAgreeWithWinding(tilted, "tilted triangle");

    // A face with one given normal and two missing ones: the missing corners get the flat normal.
    model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 1 0 0\nf 1//1 2 3\n");
    const MeshData& mixed = OnlyPart(model).mesh;
    RequireEqual(VertexAt(mixed, {0, 0, 0}).normal, (std::array<float, 3>{1.0f, 0.0f, 0.0f}), "given normal kept");
    RequireEqual(VertexAt(mixed, {1, 0, 0}).normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "generated normal");
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(2), "two corners generated");

    // A zero-length normal counts as missing and is reported.
    model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 0\nf 1//1 2//1 3//1\n");
    for (const ColoredVertex& vertex : OnlyPart(model).mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "flat normal replaces the zero one");
    }
    RequireWarning(model.warnings, "3 face corners refer to a zero-length normal");
    RequireWarning(model.warnings, "Flat normals were generated for 3 face corners");

    // Given normals are normalized but never second-guessed: a normal that disagrees with the
    // winding is kept as written (the file knows best, e.g. for deliberately inverted shading).
    model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 -3\nf 1//1 2//1 3//1\n");
    for (const ColoredVertex& vertex : OnlyPart(model).mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, 1.0f}), "normalized and Z-negated, not flipped to the front");
    }
}

HOLLOW_TEST(Obj_RemovesFacesWithoutAreaAndSaysSo) {
    // One good triangle and one with collinear corners.
    ObjModel model = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nv 2 0 0\nf 1 2 3\nf 1 2 4\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(1), "only the good triangle");
    RequireEqual(OnlyPart(model).mesh.vertices.size(), static_cast<std::size_t>(3), "the removed triangle left no vertices");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(1), "one removed");
    RequireWarning(model.warnings, "1 degenerate triangle without area was removed (first at line 6)");

    // A quad with two coincident corners loses one of its two fan triangles.
    model = Parse("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 1 1 0\nf 1 2 3 4\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(1), "one triangle left");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(1), "one removed");

    // A thin but real sliver is kept.
    model = Parse("v 0 0 0\nv 1 0 0\nv 0.5 0.000001 0\nf 1 2 3\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(1), "a sliver is not degenerate");

    // Corners that are collinear only up to rounding noise have no usable normal either. Every
    // needle below has the edge (1, 0, 0) and a second edge (L, h, 0), so the sine of the angle
    // between them is about h / L: the rule removes the triangle below 1e-10 and keeps it above.
    const std::string frame = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    model = Parse(frame + "v 10000000 0.000001 0\nf 1 2 4\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(1), "a needle with sine 1e-13 is removed");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(1), "and counted");
    RequireWarning(model.warnings, "1 degenerate triangle without area was removed (first at line 6)");
    model = Parse(frame + "v 1000000 0.00001 0\nf 1 2 4\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(1), "a needle with sine 1e-11 is removed");
    model = Parse(frame + "v 1000000 0.001 0\nf 1 2 4\n");
    RequireEqual(OnlyPart(model).mesh.TriangleCount(), static_cast<std::size_t>(2), "a needle with sine 1e-9 is kept");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(0), "and not counted");

    // Nothing left: the file is rejected, with the reason.
    const Error error = ParseFails("v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\nf 1 1 2\n", ErrorCode::CorruptData,
        "no renderable triangle");
    Require(error.message.find("2 faces read") != std::string::npos, "the message counts the faces: " + error.message);
    Require(error.message.find("2 degenerate triangles removed") != std::string::npos, "and the removals: " + error.message);
}

HOLLOW_TEST(Obj_ReportsEveryUnsupportedStatementOnce) {
    const ObjModel model = Parse(
        "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"
        "l 1 2\nl 2 3\np 1\nvp 0.5\ncurv 0 1 1 2\ncstype bspline\nbevel on\n"
        "mtllib a.mtl\nusemtl m\ns off\no x\n");
    RequireWarning(model.warnings, "Unsupported statement 'l' was ignored (2 times, first at line 5)");
    RequireWarning(model.warnings, "Unsupported statement 'p' was ignored (1 time, first at line 7)");
    RequireWarning(model.warnings, "Unsupported statement 'vp' was ignored (1 time, first at line 8)");
    RequireWarning(model.warnings, "Unsupported statement 'curv' was ignored");
    RequireWarning(model.warnings, "Unsupported statement 'cstype' was ignored");
    RequireWarning(model.warnings, "Unsupported statement 'bevel' was ignored");
    for (const char* known : {"'f'", "'v'", "'mtllib'", "'usemtl'", "'o'", "'s'"}) {
        Require(!HasWarning(model.warnings, std::string("Unsupported statement ") + known), std::string(known) + " is supported");
    }

    // Smoothing groups are accepted but not honored; flat shading inside one is reported.
    const ObjModel smooth = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\ns 1\nf 1 2 3\n");
    RequireWarning(smooth.warnings, "smoothing group");
    const ObjModel off = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\ns off\nf 1 2 3\n");
    Require(!HasWarning(off.warnings, "smoothing group"), "no smoothing note outside a group");

    // The list of warnings is bounded, and says when it was cut.
    ObjOptions options;
    options.limits.maxWarnings = 3;
    const ObjModel capped = Parse("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\na\nb\nc\nd\ne\nf1\n", options);
    RequireEqual(capped.warnings.size(), static_cast<std::size_t>(4), "three warnings and the summary");
    RequireWarning(capped.warnings, "further warnings were suppressed");
}

HOLLOW_TEST(Obj_WarnsAboutConcaveAndNonPlanarPolygonsOnly) {
    const auto warns = [](std::string_view text) {
        return HasWarning(Parse(text).warnings, "concave or not planar");
    };
    Require(warns("v 0 0 0\nv 2 0 0\nv 2 1 0\nv 1 1 0\nv 1 2 0\nv 0 2 0\nf 1 2 3 4 5 6\n"), "an L-shaped hexagon is concave");
    Require(warns("v 0 0 0\nv 1 0 0\nv 1 1 0.5\nv 0 1 0\nf 1 2 3 4\n"), "a twisted quad is not planar");
    Require(!warns("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nf 1 2 3 4\n"), "a square is fine");
    Require(!warns("v 0 0 0\nv 1 0 1\nv 1 1 1\nv 0 1 0\nf 1 2 3 4\n"), "a tilted planar quad is fine");
    Require(!warns("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"), "triangles are never reported");
    Require(!warns("v 0 0 0\nv 2 0 0\nv 3 1 0\nv 1 2 0\nv -1 1 0\nf 1 2 3 4 5\n"), "a convex pentagon is fine");
}

HOLLOW_TEST(Obj_ReportsIgnoredVertexColorsAndWeights) {
    const ObjModel model = Parse(
        "v 0 0 0 1 0 0\nv 1 0 0 0 1 0\nv 0 1 0 0 0 1\nv 1 1 0 0.5\nv 2 2 0 1\nf 1 2 3\n");
    RequireWarning(model.warnings, "Vertex colors on 3 positions were ignored (first at line 1)");
    RequireWarning(model.warnings, "The w component of 1 position is ignored (first at line 4)");
    for (const ColoredVertex& vertex : OnlyPart(model).mesh.vertices) {
        RequireEqual(vertex.color, (std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}), "colors are not imported");
    }
}

HOLLOW_TEST(Obj_ImportsVertexColorsOnlyWhenAskedAndKeepsDifferentColorsApart) {
    // Positions 1 and 4 share their coordinates but not their color; 5 is out of range.
    const std::string text = "v 0 0 0 1 0 0\nv 1 0 0 0 1 0\nv 0 1 0 0 0 1\nv 0 0 0 0.5 0.5 0.5\n"
        "v 1 1 0 2 -1 0.25\nv 2 0 0\nf 1 2 3\nf 4 2 3\nf 2 5 3\nf 2 6 5\n";
    ObjOptions options;
    options.importVertexColors = true;
    const ObjModel model = Parse(text, options);
    for (const auto& warning : model.warnings) {
        Require(warning.find("color") == std::string::npos, "imported colors are not reported as ignored: " + warning);
    }
    const auto& mesh = OnlyPart(model).mesh;
    const auto colorAt = [&](float x, float y, std::array<float, 4> color) {
        return std::count_if(mesh.vertices.begin(), mesh.vertices.end(), [&](const ColoredVertex& v) {
            return v.position[0] == x && v.position[1] == y && v.color == color;
        });
    };
    RequireEqual(colorAt(0, 0, {1, 0, 0, 1}), std::ptrdiff_t{1}, "red corner keeps its color");
    RequireEqual(colorAt(0, 0, {.5f, .5f, .5f, 1}), std::ptrdiff_t{1}, "same position with another color is a separate vertex");
    RequireEqual(colorAt(1, 1, {1, 0, .25f, 1}), std::ptrdiff_t{1}, "out-of-range components are clamped to [0, 1]");
    RequireEqual(colorAt(2, 0, {1, 1, 1, 1}), std::ptrdiff_t{1}, "a position without color is white");
    // Without the option the same file keeps the documented behavior.
    const ObjModel ignored = Parse(text);
    RequireWarning(ignored.warnings, "Vertex colors on 5 positions were ignored (first at line 1)");
    for (const ColoredVertex& vertex : OnlyPart(ignored).mesh.vertices) {
        RequireEqual(vertex.color, (std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}), "colors are not imported by default");
    }
}

HOLLOW_TEST(Obj_RejectsBinaryUtf16EmptyAndFacelessInput) {
    const Error nul = ParseFails(std::string("v 1 2\0 3\n", 9), ErrorCode::CorruptData, "NUL byte at offset 5");
    Require(nul.message.find("binary") != std::string::npos, "the message says it is binary data: " + nul.message);
    ParseFails(std::string("\xFF\xFEv\0 \0", 6), ErrorCode::Unsupported, "UTF-16");
    ParseFails(std::string("\xFE\xFF\0v\0 ", 6), ErrorCode::Unsupported, "UTF-16");

    ParseFails("", ErrorCode::CorruptData, "no renderable triangle (0 positions, 0 faces read)");
    ParseFails("# nothing but a comment\n\n   \n", ErrorCode::CorruptData, "no renderable triangle");
    ParseFails("v 0 0 0\nv 1 0 0\nv 0 1 0\n", ErrorCode::CorruptData, "(3 positions, 0 faces read)");
    ParseFails("v 0 0 0\nv 1 0 0\nv 0 1 0\nl 1 2\n", ErrorCode::CorruptData, "no renderable triangle");

    // A UTF-8 file with non-ASCII text in names and comments is fine.
    const ObjModel model = Parse("# caf\xC3\xA9\no pi\xC3\xA8" "ce\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
    RequireEqual(OnlyPart(model).name, std::string("pi\xC3\xA8" "ce"), "UTF-8 names survive");
}

HOLLOW_TEST(Obj_EnforcesEveryResourceLimit) {
    const std::string triangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";
    ObjOptions options;

    options.limits.maxPositions = 2;
    Error error = ParseFails("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", ErrorCode::ResourceLimit, "OBJ line 3", options);
    Require(error.message.find("more than 2 positions") != std::string::npos, "position limit: " + error.message);
    options = {};
    options.limits.maxPositions = 1;
    ParseFails("vt 0 0\nvt 1 1\n", ErrorCode::ResourceLimit, "more than 1 texture coordinates", options);
    ParseFails("vn 0 0 1\nvn 0 1 0\n", ErrorCode::ResourceLimit, "more than 1 normals", options);

    options = {};
    options.limits.maxFaceCorners = 3;
    ParseFails(triangle + "v 1 1 0\nf 1 2 3 4\n", ErrorCode::ResourceLimit, "4 corners exceeds the limit of 3", options);
    Parse(triangle + "f 1 2 3\n", options); // exactly at the limit is fine

    options = {};
    options.limits.maxParts = 1;
    ParseFails(triangle + "o a\nf 1 2 3\no b\nf 1 2 3\n", ErrorCode::ResourceLimit, "more than 1 parts", options);
    Parse(triangle + "o a\nf 1 2 3\no a\nf 1 3 2\n", options); // returning to a part is not a new part

    // Two triangles that share an edge make a square of exactly four vertices, so the limit is
    // tested exactly at its edge: three vertices refuse it, four accept it. (The twisted quad
    // below needs six, so it fails under either limit and tells nothing about the edge.)
    const std::string square = triangle + "v 1 1 0\nf 1 2 3\nf 2 4 3\n";
    options = {};
    options.limits.maxVerticesPerPart = 3;
    ParseFails(square, ErrorCode::ResourceLimit, "needs more than 3 vertices", options);
    ParseFails(triangle + "v 1 1 0\nf 1 2 3 4\n", ErrorCode::ResourceLimit, "needs more than 3 vertices", options);
    Parse(triangle + "f 1 2 3\n", options); // a part of exactly three vertices is fine
    Parse(triangle + "o a\nf 1 2 3\no b\nf 1 3 2\n", options); // the limit is per part, not per file
    options.limits.maxVerticesPerPart = 4;
    const ObjModel fits = Parse(square, options);
    RequireEqual(OnlyPart(fits).mesh.vertices.size(), static_cast<std::size_t>(4), "exactly four vertices fit");

    options = {};
    options.limits.maxTriangles = 1;
    ParseFails(triangle + "f 1 2 3\nf 1 3 2\n", ErrorCode::ResourceLimit, "more than 1 triangles", options);

    // More libraries than allowed: the extra ones are ignored and the file says so.
    std::string line = "mtllib";
    for (int i = 0; i < 70; ++i) {
        line += " lib" + std::to_string(i) + ".mtl";
    }
    const ObjModel model = Parse(triangle + line + "\nf 1 2 3\n");
    RequireEqual(model.materialLibraries.size(), static_cast<std::size_t>(64), "64 libraries are kept");
    RequireWarning(model.warnings, "More than 64 material libraries");
}

HOLLOW_TEST(Obj_CollectsMaterialLibraryNamesInOrderWithoutDuplicates) {
    const ObjModel model = Parse("mtllib a.mtl b.mtl\nmtllib a.mtl c.mtl\nmtllib\nmtllib dir/d.mtl\n" + kTriangle);
    const std::vector<std::string> expected{"a.mtl", "b.mtl", "c.mtl", "dir/d.mtl"};
    RequireEqual(model.materialLibraries == expected, true, "libraries in declaration order, once each");
}

HOLLOW_TEST(Obj_IsDeterministic) {
    const std::string text = ReadFixtureText("cube.obj");
    const ObjModel first = Parse(text);
    const ObjModel second = Parse(text);
    RequireEqual(first.parts.size(), second.parts.size(), "part count");
    for (std::size_t i = 0; i < first.parts.size(); ++i) {
        Require(SameMesh(first.parts[i].mesh, second.parts[i].mesh), "bit-identical meshes");
    }
    RequireEqual(first.warnings == second.warnings, true, "identical warnings");

    // Line endings do not change the result.
    std::string crlf;
    for (const char c : text) {
        if (c == '\n') {
            crlf += "\r\n";
        } else {
            crlf.push_back(c);
        }
    }
    const ObjModel converted = Parse(crlf);
    Require(SameMesh(first.parts[0].mesh, converted.parts[0].mesh), "CRLF input gives the same mesh");
    RequireEqual(first.stats.lines, converted.stats.lines, "same line count");
    RequireEqual(first.warnings == converted.warnings, true, "same warnings");
}

HOLLOW_TEST(TextScan_TokenizerStoresAtMostTheRequestedNumberOfTokens) {
    std::vector<std::string_view> tokens;
    Require(textscan::Tokenize("a b c", tokens, 3), "exactly at the cap is complete");
    RequireEqual(tokens.size(), static_cast<std::size_t>(3), "three tokens");
    Require(!textscan::Tokenize("a b c d", tokens, 3), "one token too many reports truncation");
    RequireEqual(tokens.size(), static_cast<std::size_t>(3), "the first three are kept");
    RequireEqual(std::string(tokens[2]), std::string("c"), "in order");
    Require(textscan::Tokenize("a b c   \t ", tokens, 3), "trailing blanks are not a token");
    Require(textscan::Tokenize("", tokens, 0), "an empty line fits any cap");
    Require(!textscan::Tokenize("x", tokens, 0), "a cap of zero holds nothing");
    Require(tokens.empty(), "and stores nothing");

    // A line of two hundred thousand tokens costs only the cap, not the line.
    std::string huge;
    for (int i = 0; i < 200000; ++i) {
        huge += "1 ";
    }
    Require(!textscan::Tokenize(huge, tokens, 100), "a huge line is truncated");
    RequireEqual(tokens.size(), static_cast<std::size_t>(100), "100 tokens stored");
}

// ---------------------------------------------------------------------- MTL parser ----------

HOLLOW_TEST(Mtl_ParsesDiffuseColorTextureAndDefaults) {
    const MtlLibrary library = ParseMaterials(
        "# a library\n"
        "newmtl wood\nKd 0.6 0.4 0.2\nmap_Kd wood.png\n"
        "\n"
        "newmtl grey\nKd 0.5\n"
        "newmtl plain\n"
        "newmtl Wet   stone\nmap_Kd Textures/wet stone.png\n");
    RequireEqual(library.materials.size(), static_cast<std::size_t>(4), "four materials, in file order");
    RequireEqual(library.materials[0].name, std::string("wood"), "first name");
    RequireEqual(library.materials[0].diffuse, (std::array<float, 3>{0.6f, 0.4f, 0.2f}), "Kd with three components");
    RequireEqual(library.materials[0].diffuseTexture, std::string("wood.png"), "map_Kd");
    RequireEqual(library.materials[1].name, std::string("grey"), "second name");
    RequireEqual(library.materials[1].diffuse, (std::array<float, 3>{0.5f, 0.5f, 0.5f}), "one value means grey");
    RequireEqual(library.materials[1].diffuseTexture, std::string(), "no texture");
    RequireEqual(library.materials[2].name, std::string("plain"), "third name");
    RequireEqual(library.materials[2].diffuse, (std::array<float, 3>{0.8f, 0.8f, 0.8f}), "default Kd is light grey");
    RequireEqual(library.materials[2].diffuseTexture, std::string(), "default has no texture");
    RequireEqual(library.materials[3].name, std::string("Wet stone"), "names are re-joined with single spaces");
    RequireEqual(library.materials[3].diffuseTexture, std::string("Textures/wet stone.png"), "file names keep their spaces");
    RequireEqual(library.materials[3].diffuse, (std::array<float, 3>{0.8f, 0.8f, 0.8f}), "Kd stays at the default");
    RequireNoWarnings(library.warnings);

    // The last Kd of a material wins.
    const MtlLibrary twice = ParseMaterials("newmtl m\nKd 0.1 0.2 0.3\nKd 0.9 0.8 0.7\n");
    RequireEqual(twice.materials[0].diffuse, (std::array<float, 3>{0.9f, 0.8f, 0.7f}), "later Kd replaces the earlier");
    // Boundary values are valid as written.
    const MtlLibrary edges = ParseMaterials("newmtl m\nKd 0 1 0.5\n");
    RequireEqual(edges.materials[0].diffuse, (std::array<float, 3>{0.0f, 1.0f, 0.5f}), "0 and 1 are in range");
    RequireNoWarnings(edges.warnings);
}

HOLLOW_TEST(Mtl_ReportsEveryIgnoredPropertyOnce) {
    const MtlLibrary library = ParseMaterials(
        "newmtl m\n"
        "Ka 0.1 0.1 0.1\n"      // line 2
        "Kd 0.2 0.3 0.4\n"
        "Ks 1 1 1\n"            // line 4
        "Ks 0.5 0.5 0.5\n"
        "Ke 0 0 0\n"
        "Ns 50\n"
        "Ni 1.5\n"
        "d 0.5\n"
        "Tr 0.5\n"
        "illum 2\n"
        "bump normal.png\n"
        "map_Ks s.png\n"
        "map_d a.png\n"
        "refl -type sphere s.png\n"
        "newmtl n\n"
        "Pr 0.5\n"
        "Ks 0 0 0\n");
    RequireEqual(library.materials.size(), static_cast<std::size_t>(2), "both materials are kept");
    RequireEqual(library.materials[0].diffuse, (std::array<float, 3>{0.2f, 0.3f, 0.4f}), "the supported Kd is applied");
    RequireWarning(library.warnings, "Unsupported material property 'Ka' was ignored (1 time, first at line 2)");
    RequireWarning(library.warnings, "Unsupported material property 'Ks' was ignored (3 times, first at line 4)");
    for (const char* keyword : {"Ke", "Ns", "Ni", "d", "Tr", "illum", "bump", "map_Ks", "map_d", "refl", "Pr"}) {
        RequireWarning(library.warnings, std::string("Unsupported material property '") + keyword + "' was ignored");
    }
    Require(!HasWarning(library.warnings, "property 'Kd'"), "Kd is supported");
    Require(!HasWarning(library.warnings, "property 'map_Kd'"), "map_Kd is supported");
    RequireEqual(library.warnings.size(), static_cast<std::size_t>(13), "one warning per distinct property");
}

HOLLOW_TEST(Mtl_ClampsOrRejectsOutOfRangeDiffuseValuesAndSaysSo) {
    const MtlLibrary library = ParseMaterials(
        "newmtl clamp\nKd 2 0.5 1.5\n"                // line 2: clamped
        "newmtl negative\nKd -0.1 0.5 0.5\n"          // 4: ignored
        "newmtl text\nKd 0.1 abc 0.2\n"               // 6: ignored
        "newmtl count\nKd 0.1 0.2\n"                  // 8: ignored
        "newmtl spectral\nKd spectral sample.rfl 1\n" // 10: unsupported
        "newmtl xyz\nKd xyz 0.3 0.3 0.3\n"            // 12: unsupported
        "newmtl nonfinite\nKd nan 0 0\n"              // 14: ignored
        "newmtl single\nKd 7\n"                       // 16: clamped
        "newmtl none\nKd\n");                         // 18: ignored
    const auto color = [&](std::size_t index) { return library.materials[index].diffuse; };
    RequireEqual(library.materials.size(), static_cast<std::size_t>(9), "all materials exist");
    RequireEqual(color(0), (std::array<float, 3>{1.0f, 0.5f, 1.0f}), "components above 1 are clamped");
    for (const std::size_t index : {1u, 2u, 3u, 4u, 5u, 6u, 8u}) {
        RequireEqual(color(index), (std::array<float, 3>{0.8f, 0.8f, 0.8f}),
            "an invalid Kd leaves the default color of '" + library.materials[index].name + "'");
    }
    RequireEqual(color(7), (std::array<float, 3>{1.0f, 1.0f, 1.0f}), "a single value above 1 is clamped to white");
    RequireWarning(library.warnings, "2 diffuse colors have components above 1, which were clamped to 1 (first at line 2)");
    RequireWarning(library.warnings, "Line 4: negative diffuse component '-0.1'");
    RequireWarning(library.warnings, "Line 6: 'abc' is not a finite number");
    RequireWarning(library.warnings, "Line 8: 'Kd' needs 1 or 3 numbers (got 2)");
    RequireWarning(library.warnings, "Line 10: 'Kd spectral' is not supported");
    RequireWarning(library.warnings, "Line 12: 'Kd xyz' is not supported");
    RequireWarning(library.warnings, "Line 14: 'nan' is not a finite number");
    RequireWarning(library.warnings, "Line 18: 'Kd' needs 1 or 3 numbers (got 0)");
}

HOLLOW_TEST(Mtl_SkipsMapOptionsToFindTheFileName) {
    const MtlLibrary library = ParseMaterials(
        "newmtl a\nmap_Kd -s 2 2 2 -o 0.5 0.5 tex_a.png\n"
        "newmtl b\nmap_Kd -clamp on -blendu off tex_b.png\n"
        "newmtl c\nmap_Kd -mm 0 1 tex_c.png\n"
        "newmtl d\nmap_Kd -s 2 tex_d.png\n"
        "newmtl e\nmap_Kd -bm 1.5 -imfchan r -texres 256 tex_e.png\n"
        "newmtl f\nmap_Kd my textures/stone wall.png\n"
        "newmtl g\nmap_Kd -t 0 0 0 -o 1 2 -s 3 tex g with spaces.png\n"
        "newmtl h\nmap_Kd -o -0.5 0.25 negative_offset.png\n"
        "newmtl i\nmap_Kd   spaced.png   \n");
    const std::vector<std::string> expected{"tex_a.png", "tex_b.png", "tex_c.png", "tex_d.png", "tex_e.png",
        "my textures/stone wall.png", "tex g with spaces.png", "negative_offset.png", "spaced.png"};
    RequireEqual(library.materials.size(), expected.size(), "all nine materials");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        RequireEqual(library.materials[i].diffuseTexture, expected[i], "file name of material " + library.materials[i].name);
    }
    // Options are skipped, not honored - and the library says so once, counting the statements.
    RequireWarning(library.warnings, "The options of 7 map_Kd statements (scale, offset, clamp, ...) are ignored (first at line 2)");
    RequireEqual(library.warnings.size(), static_cast<std::size_t>(1), "nothing else to report");
}

HOLLOW_TEST(Mtl_IgnoresBrokenTextureStatementsWithAWarning) {
    const MtlLibrary library = ParseMaterials(
        "newmtl unknown\nmap_Kd -wobble 3 x.png\n"   // line 2
        "newmtl noValue\nmap_Kd -s\n"                 // 4
        "newmtl noName\nmap_Kd\n"                     // 6
        "newmtl onlyOptions\nmap_Kd -s 1 2 3\n"       // 8
        "newmtl good\nmap_Kd good.png\n");
    RequireEqual(library.materials.size(), static_cast<std::size_t>(5), "materials survive their broken statements");
    for (std::size_t i = 0; i < 4; ++i) {
        RequireEqual(library.materials[i].diffuseTexture, std::string(),
            "no texture for '" + library.materials[i].name + "'");
    }
    RequireEqual(library.materials[4].diffuseTexture, std::string("good.png"), "the good one is unaffected");
    RequireWarning(library.warnings, "Line 2: unknown map option '-wobble'; the texture of material 'unknown' is ignored.");
    RequireWarning(library.warnings, "Line 4: the map option is missing its value; the texture of material 'noValue' is ignored.");
    RequireWarning(library.warnings, "Line 6: 'map_Kd' without a file name; the texture of material 'noName' is ignored.");
    RequireWarning(library.warnings, "Line 8: 'map_Kd' without a file name");
}

HOLLOW_TEST(Mtl_ReportsDuplicateUnnamedAndOrphanStatements) {
    const MtlLibrary library = ParseMaterials(
        "Kd 1 0 0\n"                  // line 1: before any newmtl
        "newmtl a\nKd 0.1 0.1 0.1\n"
        "newmtl a\nKd 0.9 0.9 0.9\n"  // line 4: duplicate, ignored with its properties
        "newmtl\nKd 0.2 0.2 0.2\n"    // line 6: unnamed
        "newmtl b\nKd 0.3 0.3 0.3\n");
    RequireEqual(library.materials.size(), static_cast<std::size_t>(2), "a and b");
    RequireEqual(library.materials[0].name, std::string("a"), "first name");
    RequireEqual(library.materials[0].diffuse, (std::array<float, 3>{0.1f, 0.1f, 0.1f}), "the first definition is kept");
    RequireEqual(library.materials[1].name, std::string("b"), "second name");
    RequireEqual(library.materials[1].diffuse, (std::array<float, 3>{0.3f, 0.3f, 0.3f}), "properties go to the right material");
    RequireWarning(library.warnings, "Line 1: 'Kd' appears before any 'newmtl' and is ignored.");
    RequireWarning(library.warnings, "Line 4: material 'a' is defined again; the first definition is kept and this one is ignored.");
    RequireWarning(library.warnings, "Line 6: 'newmtl' without a name; its properties are ignored.");
    RequireEqual(library.warnings.size(), static_cast<std::size_t>(3), "nothing else to report");
}

HOLLOW_TEST(Mtl_ToleratesEveryTextLayoutOfTheSameLibrary) {
    const std::string baseline = "newmtl wood\nKd 0.6 0.4 0.2\nmap_Kd wood.png\n";
    const MtlLibrary reference = ParseMaterials(baseline);
    const auto same = [&](const std::string& text, std::string_view label) {
        const MtlLibrary library = ParseMaterials(text);
        RequireEqual(library.materials.size(), static_cast<std::size_t>(1), std::string(label) + ": one material");
        RequireEqual(library.materials[0].name, reference.materials[0].name, std::string(label) + ": name");
        RequireEqual(library.materials[0].diffuse, reference.materials[0].diffuse, std::string(label) + ": diffuse");
        RequireEqual(library.materials[0].diffuseTexture, reference.materials[0].diffuseTexture, std::string(label) + ": texture");
        RequireNoWarnings(library.warnings);
    };
    same("newmtl wood\r\nKd 0.6 0.4 0.2\r\nmap_Kd wood.png\r\n", "CRLF");
    same("newmtl wood\rKd 0.6 0.4 0.2\rmap_Kd wood.png", "CR only");
    same("\xEF\xBB\xBFnewmtl wood\nKd 0.6 0.4 0.2\nmap_Kd wood.png", "byte order mark");
    same("  newmtl\twood \n\tKd   0.6\t0.4 0.2  \n map_Kd   wood.png  \n", "blanks");
    same("# header\nnewmtl wood # the wood\n\n# gap\nKd 0.6 0.4 0.2 # tint\nmap_Kd wood.png #file\n", "comments");
    same("newmtl wood\nKd 0.6 \\\n 0.4 \\\n 0.2\nmap_Kd wood.png\n", "continuations");
    same("newmtl wood\nKd 0.6\\\n0.4\\\n0.2\nmap_Kd wood.png\n", "continuations touching the text");

    // A library without any material is valid and just empty.
    for (const char* text : {"", "\n", "# only a comment\n", "   \n\t\n"}) {
        const MtlLibrary empty = ParseMaterials(text);
        Require(empty.materials.empty(), "no materials in '" + std::string(text) + "'");
        RequireNoWarnings(empty.warnings);
    }
}

HOLLOW_TEST(Mtl_RejectsBinaryAndUtf16AndEnforcesItsLimits) {
    RequireError(ParseMtl(std::string("newmtl a\0b\n", 11)), ErrorCode::CorruptData, "NUL byte at offset 8");
    RequireError(ParseMtl(std::string("\xFF\xFEn\0e\0", 6)), ErrorCode::Unsupported, "UTF-16");
    RequireError(ParseMtl(std::string("\xFE\xFF\0n\0e", 6)), ErrorCode::Unsupported, "UTF-16");

    MtlLimits limits;
    limits.maxMaterials = 2;
    RequireError(ParseMtl("newmtl a\nnewmtl b\nnewmtl c\n", limits), ErrorCode::ResourceLimit, "MTL line 3");
    RequireError(ParseMtl("newmtl a\nnewmtl b\nnewmtl c\n", limits), ErrorCode::ResourceLimit, "more than 2 materials");
    // Exactly the limit is fine, and a duplicate does not count as another material.
    RequireEqual(ParseMaterials("newmtl a\nnewmtl b\n", limits).materials.size(), static_cast<std::size_t>(2), "at the limit");
    RequireEqual(ParseMaterials("newmtl a\nnewmtl b\nnewmtl a\nnewmtl b\n", limits).materials.size(), static_cast<std::size_t>(2),
        "duplicates are ignored, not counted");

    // The warnings are bounded and the cut is announced.
    limits = {};
    limits.maxWarnings = 2;
    const MtlLibrary noisy = ParseMaterials("newmtl a\nA 1\nB 1\nC 1\nD 1\nE 1\n", limits);
    RequireEqual(noisy.warnings.size(), static_cast<std::size_t>(3), "two warnings and the note");
    RequireWarning(noisy.warnings, "1 further warning was suppressed.");

    // A statement with more tokens than anything legitimate is dropped with a warning, and does not
    // let the following lines attach to the wrong material.
    std::string longLine = "map_Kd";
    for (int i = 0; i < 5000; ++i) {
        longLine += " x";
    }
    const MtlLibrary huge = ParseMaterials("newmtl a\n" + longLine + "\nKd 0.1 0.1 0.1\n");
    RequireEqual(huge.materials.size(), static_cast<std::size_t>(1), "the material exists");
    RequireEqual(huge.materials[0].diffuseTexture, std::string(), "the long statement is ignored");
    RequireEqual(huge.materials[0].diffuse, (std::array<float, 3>{0.1f, 0.1f, 0.1f}), "the next line still applies");
    RequireWarning(huge.warnings, "Line 2: a 'map_Kd' statement with more than 4096 tokens is ignored.");
}

// ----------------------------------------------------------------- OBJ: hostile sizes -------

HOLLOW_TEST(Obj_BoundsTheTokensOfASingleStatement) {
    std::string polygon = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf";
    for (int i = 0; i < 6000; ++i) {
        polygon += " 1";
    }
    // Far more corners than the (default) limit: the statement is rejected for what it is, without
    // building a token list as long as the line.
    ParseFails(polygon + "\n", ErrorCode::ResourceLimit, "OBJ line 4: a 'f' statement has more than");

    // An unsupported statement may legitimately be that long (a polyline): it is ignored and reported.
    std::string polyline = "v 0 0 0\nv 1 0 0\nv 0 1 0\nl";
    for (int i = 0; i < 6000; ++i) {
        polyline += " 1";
    }
    const ObjModel model = Parse(polyline + "\nf 1 2 3\n");
    RequireWarning(model.warnings, "Unsupported statement 'l' was ignored (1 time, first at line 4)");
    RequireEqual(model.stats.triangles, static_cast<std::size_t>(1), "the triangle after it is read");

    // With a larger configured limit, a face of exactly that many corners is read - the token cap
    // follows the limit - and one corner more is a clean error.
    ObjOptions options;
    options.limits.maxFaceCorners = 5000;
    std::string atLimit = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf";
    for (int i = 0; i < 5000; ++i) {
        atLimit += i % 3 == 0 ? " 1" : (i % 3 == 1 ? " 2" : " 3");
    }
    const ObjModel accepted = Parse(atLimit + "\n", options);
    RequireEqual(accepted.stats.faces, static_cast<std::size_t>(1), "the 5000-corner face is read");
    Require(accepted.stats.triangles > 1000, "and triangulated (the repeated corners make many degenerate triangles)");
    Require(accepted.stats.degenerateTriangles > 1000, "which are counted");
    std::string tooBig = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf";
    for (int i = 0; i < 5001; ++i) {
        tooBig += " 1";
    }
    ParseFails(tooBig + "\n", ErrorCode::ResourceLimit, "5001 corners exceeds the limit of 5000", options);
}

HOLLOW_TEST(Obj_SharesVerticesAcrossALargeGridAndStaysValid) {
    // 200 x 200 quads on one plane: 40401 positions, 80000 triangles. All faces are coplanar, so
    // every position has one normal and one texture coordinate pair: the parser must end with
    // exactly one vertex per grid point.
    constexpr int kCells = 200;
    constexpr int kPoints = kCells + 1;
    std::string text;
    text.reserve(4'000'000);
    for (int y = 0; y < kPoints; ++y) {
        for (int x = 0; x < kPoints; ++x) {
            text += "v " + std::to_string(x) + " " + std::to_string(y) + " 0\n";
        }
    }
    for (int y = 0; y < kPoints; ++y) {
        for (int x = 0; x < kPoints; ++x) {
            text += "vt " + std::to_string(static_cast<double>(x) / kCells) + " " + std::to_string(static_cast<double>(y) / kCells) + "\n";
        }
    }
    text += "vn 0 0 1\n";
    for (int y = 0; y < kCells; ++y) {
        for (int x = 0; x < kCells; ++x) {
            const int a = y * kPoints + x + 1;
            const int b = a + 1;
            const int c = a + kPoints + 1;
            const int d = a + kPoints;
            text += "f " + std::to_string(a) + "/" + std::to_string(a) + "/1 " + std::to_string(b) + "/" + std::to_string(b)
                + "/1 " + std::to_string(c) + "/" + std::to_string(c) + "/1 " + std::to_string(d) + "/" + std::to_string(d) + "/1\n";
        }
    }
    const ObjModel model = Parse(text);
    const MeshData& mesh = OnlyPart(model).mesh;
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(kPoints * kPoints), "one vertex per grid point");
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(kCells * kCells * 2), "two triangles per cell");
    RequireOk(ValidateMeshData(mesh));
    RequireNoWarnings(model.warnings);
    RequireEqual(model.stats.faces, static_cast<std::size_t>(kCells * kCells), "faces");
    // Spot-check the orientation of a few triangles instead of all 80000 (the other tests do).
    for (const std::size_t triangle : {0u, 777u, 79999u}) {
        const Vec front = FrontNormal(mesh, triangle);
        Require(front.z < -0.99, "triangle " + std::to_string(triangle) + " faces -Z, toward a viewer on the engine's -Z side");
    }
}

// ------------------------------------------------------------------------- model loader ----

HOLLOW_TEST(ModelLoader_LoadsTheSmallestModelWithTheDefaultMaterial) {
    const ModelData model = RequireValue(LoadFixture("triangle.obj"));
    RequireEqual(model.source, std::string("Models/triangle.obj"), "source path");
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "one part");
    RequireEqual(model.parts[0].name, std::string(), "unnamed part");
    RequireEqual(model.parts[0].mesh.vertices.size(), static_cast<std::size_t>(3), "three vertices");
    RequireEqual(model.parts[0].mesh.TriangleCount(), static_cast<std::size_t>(1), "one triangle");
    RequireEqual(model.VertexCount(), static_cast<std::size_t>(3), "vertex count");
    RequireEqual(model.TriangleCount(), static_cast<std::size_t>(1), "triangle count");
    RequireOk(ValidateMeshData(model.parts[0].mesh));
    RequireNormalsAgreeWithWinding(model.parts[0].mesh, "triangle.obj");

    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "the implicit material");
    Require(model.materials[0].isDefault, "it is marked as the default");
    RequireEqual(model.materials[0].name, std::string("default"), "named 'default'");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.8f, 0.8f, 0.8f}), "light grey");
    RequireEqual(model.materials[0].diffuseTexture, std::string(), "untextured");
    RequireEqual(model.parts[0].materialIndex, static_cast<std::size_t>(0), "the part uses it");

    RequireEqual(model.bounds.min.x, 0.0f, "bounds min x");
    RequireEqual(model.bounds.max.x, 1.0f, "bounds max x");
    RequireEqual(model.bounds.max.y, 1.0f, "bounds max y");
    RequireEqual(model.bounds.min.z, 0.0f, "flat in Z");
    RequireEqual(model.bounds.max.z, 0.0f, "flat in Z");
    // Only the parser's own notes: no material problem, because there is no material to find.
    RequireEqual(model.warnings.size(), static_cast<std::size_t>(2), "generated normals and default texture coordinates");
    RequireWarning(model.warnings, "Flat normals were generated");
    RequireWarning(model.warnings, "without texture coordinates");
}

HOLLOW_TEST(ModelLoader_TriangulatesTheQuadAndKeepsItsNormalsAndUvs) {
    const ModelData model = RequireValue(LoadFixture("quad.obj"));
    const MeshData& mesh = model.parts.at(0).mesh;
    RequireEqual(mesh.TriangleCount(), static_cast<std::size_t>(2), "a quad makes two triangles");
    RequireEqual(mesh.vertices.size(), static_cast<std::size_t>(4), "four corners");
    RequireNoWarnings(model.warnings);
    RequireNormalsAgreeWithWinding(mesh, "quad.obj");
    for (const ColoredVertex& vertex : mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "the file's +Z normal is -Z in engine space");
    }
    // vt (0,0) is the bottom-left of the picture; the engine's texture origin is top-left.
    RequireEqual(VertexAt(mesh, {-1, -1, 0}).uv, (std::array<float, 2>{0.0f, 1.0f}), "bottom-left corner");
    RequireEqual(VertexAt(mesh, {1, -1, 0}).uv, (std::array<float, 2>{1.0f, 1.0f}), "bottom-right corner");
    RequireEqual(VertexAt(mesh, {1, 1, 0}).uv, (std::array<float, 2>{1.0f, 0.0f}), "top-right corner");
    RequireEqual(VertexAt(mesh, {-1, 1, 0}).uv, (std::array<float, 2>{0.0f, 0.0f}), "top-left corner");
}

HOLLOW_TEST(ModelLoader_LoadsACubeWithItsMaterialLibraryAndTextureReference) {
    const ModelData model = RequireValue(LoadFixture("cube.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "one object");
    RequireEqual(model.parts[0].name, std::string("Cube"), "the object name is kept");
    RequireEqual(model.parts[0].mesh.vertices.size(), static_cast<std::size_t>(24), "4 vertices per face");
    RequireEqual(model.parts[0].mesh.TriangleCount(), static_cast<std::size_t>(12), "2 triangles per face");
    RequireOk(ValidateMeshData(model.parts[0].mesh));
    RequireEqual(model.stats.faces, static_cast<std::size_t>(6), "six quads");
    RequireEqual(model.stats.positions, static_cast<std::size_t>(8), "eight positions");

    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "just the library's material");
    RequireEqual(model.materials[0].name, std::string("wood"), "material name");
    Require(!model.materials[0].isDefault, "not the default");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.6f, 0.4f, 0.2f}), "Kd");
    // The texture is named relative to the library, and the library sits next to the OBJ.
    RequireEqual(model.materials[0].diffuseTexture, std::string("Models/wood.png"), "texture as an asset path");
    RequireNoWarnings(model.warnings);

    // The cube is a closed solid, correctly oriented and not mirrored.
    const MeshData& mesh = model.parts[0].mesh;
    RequireNormalsAgreeWithWinding(mesh, "cube.obj");
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        const Vec a = PositionOf(mesh.vertices[mesh.indices[t * 3]]);
        Require(Dot(FrontNormal(mesh, t), a) > 0.0, "triangle " + std::to_string(t) + " faces away from the cube's center");
    }
    RequireEqual(model.bounds.min.x, -0.5f, "bounds min x");
    RequireEqual(model.bounds.max.z, 0.5f, "bounds max z");
}

HOLLOW_TEST(ModelLoader_ResolvesRelativeIndicesInTheFixture) {
    const ModelData model = RequireValue(LoadFixture("negative_indices.obj"));
    RequireEqual(model.parts.at(0).mesh.TriangleCount(), static_cast<std::size_t>(2), "two faces");
    RequireEqual(model.parts[0].mesh.vertices.size(), static_cast<std::size_t>(6), "two sets of three positions");
    Require(HasTriangle(model.parts[0].mesh, Tri({0, 0, 0}, {0, 1, 0}, {1, 0, 0})), "first face at z = 0");
    Require(HasTriangle(model.parts[0].mesh, Tri({0, 0, 1}, {0, 1, 1}, {1, 0, 1})), "second face at z = -1 in the file");
    // Both faces name the only normal, so both carry it: (0,0,1) in the file, (0,0,-1) here.
    for (const ColoredVertex& vertex : model.parts[0].mesh.vertices) {
        RequireEqual(vertex.normal, (std::array<float, 3>{0.0f, 0.0f, -1.0f}), "shared normal");
    }
    RequireNoWarnings(model.warnings);
}

HOLLOW_TEST(ModelLoader_GeneratesNormalsAndDefaultsMissingTextureCoordinates) {
    const ModelData model = RequireValue(LoadFixture("missing_normals.obj"));
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(6), "every corner of both faces");
    RequireEqual(model.stats.defaultedTexCoords, static_cast<std::size_t>(3), "only the second face lacks texture coordinates");
    RequireWarning(model.warnings, "Flat normals were generated for 6 face corners");
    RequireWarning(model.warnings, "3 face corners without texture coordinates received (0, 0)");
    RequireNormalsAgreeWithWinding(model.parts.at(0).mesh, "missing_normals.obj");
    RequireEqual(VertexAt(model.parts[0].mesh, {2, 0, 0}).uv, (std::array<float, 2>{0.0f, 0.0f}), "defaulted uv");
    RequireEqual(VertexAt(model.parts[0].mesh, {1, 0, 0}).uv, (std::array<float, 2>{1.0f, 1.0f}), "real uv of the first face (vt 1 0)");
}

HOLLOW_TEST(ModelLoader_KeepsObjectsAsPartsWithTheirOwnMaterials) {
    const ModelData model = RequireValue(LoadFixture("multi_object.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(2), "two parts");
    RequireEqual(model.parts[0].name, std::string("first"), "first part");
    RequireEqual(model.parts[1].name, std::string("second"), "second part");
    RequireEqual(model.parts[0].mesh.TriangleCount(), static_cast<std::size_t>(2), "first part gets the later group too");
    RequireEqual(model.parts[1].mesh.TriangleCount(), static_cast<std::size_t>(1), "second part");
    RequireEqual(model.materials.size(), static_cast<std::size_t>(2), "red and blue");
    RequireEqual(model.materials[0].name, std::string("red"), "materials in order of first use");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{1.0f, 0.0f, 0.0f}), "red");
    RequireEqual(model.materials[1].name, std::string("blue"), "blue");
    RequireEqual(model.materials[1].diffuse, (std::array<float, 3>{0.0f, 0.0f, 1.0f}), "blue");
    RequireEqual(model.parts[0].materialIndex, static_cast<std::size_t>(0), "first part is red");
    RequireEqual(model.parts[1].materialIndex, static_cast<std::size_t>(1), "second part is blue");
    // Part bounds are separate, the model's bounds are their union.
    RequireEqual(model.parts[0].bounds.min.x, 0.0f, "first part min x");
    RequireEqual(model.parts[0].bounds.max.x, 5.0f, "first part spans the two groups, 0..1 and 4..5");
    RequireEqual(model.parts[1].bounds.min.x, 2.0f, "second part min x");
    RequireEqual(model.parts[1].bounds.max.x, 3.0f, "second part max x");
    RequireEqual(model.bounds.min.x, 0.0f, "model min x");
    RequireEqual(model.bounds.max.x, 5.0f, "model max x");
    RequireEqual(model.bounds.max.y, 1.0f, "model max y");
}

HOLLOW_TEST(ModelLoader_ReportsEverythingItIgnoresInAnUnsupportedFile) {
    const ModelData model = RequireValue(LoadFixture("unsupported.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "the geometry still loads");
    RequireEqual(model.parts[0].mesh.TriangleCount(), static_cast<std::size_t>(1), "one triangle");
    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "one material");
    RequireEqual(model.materials[0].name, std::string("shiny"), "its name");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.8f, 0.2f, 0.2f}), "the supported Kd is used");
    // OBJ side.
    RequireWarning(model.warnings, "Unsupported statement 'vp' was ignored");
    RequireWarning(model.warnings, "Unsupported statement 'l' was ignored (2 times, first at line 10)");
    RequireWarning(model.warnings, "Unsupported statement 'p' was ignored");
    RequireWarning(model.warnings, "Unsupported statement 'curv' was ignored");
    RequireWarning(model.warnings, "Vertex colors on 1 position were ignored");
    RequireWarning(model.warnings, "The w component of 1 position is ignored");
    RequireWarning(model.warnings, "smoothing group");
    // MTL side: every property the engine does not use is named, with the library it came from.
    for (const char* property : {"Ka", "Ks", "Ns", "d", "illum", "bump"}) {
        RequireWarning(model.warnings, std::string("Models/unsupported.mtl: Unsupported material property '") + property + "' was ignored");
    }
}

HOLLOW_TEST(ModelLoader_UsesTheDefaultMaterialWhenTheLibraryIsMissing) {
    const ModelData model = RequireValue(LoadFixture("missing_material.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(1), "geometry loads");
    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "only the default material");
    Require(model.materials[0].isDefault, "default material");
    RequireWarning(model.warnings, "Material library 'Models/does_not_exist.mtl' could not be read");
    RequireWarning(model.warnings, "its materials are unavailable");
    RequireWarning(model.warnings, "Material 'stone' (used by '(unnamed)') is not defined in any loaded material library "
        "(declared: does_not_exist.mtl); the default material is used.");
}

HOLLOW_TEST(ModelLoader_DoesNotCheckTextureFilesAtThisStage) {
    // Whether a texture exists is the texture loader's business: the model data names the asset
    // path and the engine then shows the fallback texture and logs the failure once.
    const ModelData model = RequireValue(LoadFixture("missing_texture.obj"));
    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "one material");
    RequireEqual(model.materials[0].name, std::string("mossy"), "its name");
    RequireEqual(model.materials[0].diffuseTexture, std::string("Models/Textures/not_there.png"), "path as written, resolved");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.5f, 0.7f, 0.5f}), "Kd");
    Require(!HasWarning(model.warnings, "not_there"), "the missing file is not reported at this stage: " + AllWarnings(model.warnings));
}

HOLLOW_TEST(ModelLoader_DropsDegenerateTrianglesButRejectsAModelMadeOfNothingElse) {
    const ModelData partial = RequireValue(LoadFixture("degenerate_partial.obj"));
    RequireEqual(partial.TriangleCount(), static_cast<std::size_t>(1), "the good triangle survives");
    RequireWarning(partial.warnings, "1 degenerate triangle without area was removed");

    RequireError(LoadFixture("degenerate.obj"), ErrorCode::CorruptData, "no renderable triangle");
    RequireError(LoadFixture("degenerate.obj"), ErrorCode::CorruptData, "Cannot load model 'Models/degenerate.obj'");
}

HOLLOW_TEST(ModelLoader_RejectsBrokenFilesWithPreciseErrors) {
    RequireError(LoadFixture("empty.obj"), ErrorCode::CorruptData, "no renderable triangle (0 positions, 0 faces read)");
    RequireError(LoadFixture("corrupt.obj"), ErrorCode::CorruptData, "NUL byte");
    RequireError(LoadFixture("out_of_range.obj"), ErrorCode::CorruptData, "OBJ line 5: position index 4");
    RequireError(LoadFixture("out_of_range.obj"), ErrorCode::CorruptData, "Cannot load model 'Models/out_of_range.obj'");
    RequireError(LoadFixture("does_not_exist.obj"), ErrorCode::NotFound, "Models/does_not_exist.obj");
    RequireError(LoadFixture("does_not_exist.obj"), ErrorCode::NotFound, "Cannot load model");
    // Not an OBJ: refused by extension, before any file is opened.
    RequireError(LoadFixture("cube.mtl"), ErrorCode::Unsupported, "only Wavefront OBJ models (.obj) are supported");
    RequireError(LoadModelData(FixtureResolver(), Path("Models/cube"), {}), ErrorCode::Unsupported, "only Wavefront OBJ");
    RequireError(LoadModelData(FixtureResolver(), Path("Models/model.fbx"), {}), ErrorCode::Unsupported, "only Wavefront OBJ");
}

HOLLOW_TEST(ModelLoader_AppliesFileSizeAndParserLimits) {
    ModelLoadOptions options;
    options.maxObjBytes = 100;
    RequireError(LoadFixture("cube.obj", options), ErrorCode::ResourceLimit, "100 byte limit");

    // An oversized material library costs the materials, not the model.
    options = {};
    options.maxMtlBytes = 10;
    const ModelData model = RequireValue(LoadFixture("cube.obj", options));
    Require(model.materials.at(0).isDefault, "default material instead of the unreadable library's");
    RequireWarning(model.warnings, "Material library 'Models/cube.mtl' could not be read");
    RequireWarning(model.warnings, "10 byte limit");
    RequireWarning(model.warnings, "Material 'wood' (used by 'Cube') is not defined in any loaded material library");

    options = {};
    options.obj.maxTriangles = 5;
    RequireError(LoadFixture("cube.obj", options), ErrorCode::ResourceLimit, "more than 5 triangles");
    options = {};
    options.mtl.maxMaterials = 0;
    const ModelData noMaterials = RequireValue(LoadFixture("cube.obj", options));
    RequireWarning(noMaterials.warnings, "Material library 'Models/cube.mtl' is invalid");
    RequireWarning(noMaterials.warnings, "more than 0 materials");
}

namespace {

// A tree of small text files for the loader tests that need layouts the shared fixtures do not have.
struct Tree {
    TempDirectory directory;

    Tree& Add(const std::filesystem::path& relative, std::string_view contents) {
        directory.Write(relative, contents);
        return *this;
    }

    Result<ModelData> Load(std::string_view obj, const ModelLoadOptions& options = {}) const {
        const AssetResolver resolver = RequireValue(AssetResolver::Create(directory.Path()));
        return LoadModelData(resolver, Path(obj), options);
    }
};

const std::string kOneTriangle = "v 0 0 0\nv 1 0 0\nv 0 1 0\n";

} // namespace

HOLLOW_TEST(ModelLoader_ResolvesLibrariesAndTexturesRelativeToTheirOwnFolder) {
    Tree tree;
    tree.Add("m/a.obj", "mtllib lib/a.mtl\nusemtl one\n" + kOneTriangle + "f 1 2 3\n");
    tree.Add("m/lib/a.mtl", "newmtl one\nmap_Kd ../tex/a.png\n");
    const ModelData model = RequireValue(tree.Load("m/a.obj"));
    RequireEqual(model.materials.at(0).diffuseTexture, std::string("m/tex/a.png"), "'..' is resolved from the library's folder");

    tree.Add("m/b.obj", "mtllib lib/a.mtl lib/b.mtl\nusemtl two\n" + kOneTriangle + "f 1 2 3\n");
    tree.Add("m/lib/b.mtl", "newmtl two\nmap_Kd b.png\n");
    RequireEqual(RequireValue(tree.Load("m/b.obj")).materials.at(0).diffuseTexture, std::string("m/lib/b.png"),
        "a bare file name sits next to the library");

    // A name written with Windows separators works the same.
    tree.Add("m/c.obj", "mtllib lib\\b.mtl\nusemtl two\n" + kOneTriangle + "f 1 2 3\n");
    RequireEqual(RequireValue(tree.Load("m/c.obj")).materials.at(0).diffuseTexture, std::string("m/lib/b.png"),
        "backslashes are separators");

    // Texture references that leave the asset root, or are not paths at all, drop the texture - not the model.
    tree.Add("m/d.obj", "mtllib bad.mtl\nusemtl up\n" + kOneTriangle + "f 1 2 3\n");
    tree.Add("m/bad.mtl",
        "newmtl up\nKd 0.1 0.2 0.3\nmap_Kd ../../../x.png\n"
        "newmtl abs\nmap_Kd /etc/passwd\n"
        "newmtl drive\nmap_Kd C:\\x.png\n");
    const ModelData bad = RequireValue(tree.Load("m/d.obj"));
    RequireEqual(bad.materials.at(0).diffuseTexture, std::string(), "no texture");
    RequireEqual(bad.materials.at(0).diffuse, (std::array<float, 3>{0.1f, 0.2f, 0.3f}), "the color is still used");
    RequireWarning(bad.warnings, "Texture '../../../x.png' of material 'up' in 'm/bad.mtl' is not a valid asset path");
    RequireWarning(bad.warnings, "the path escapes the asset root");
    // Materials nobody uses are not examined: only 'up' is referenced.
    Require(!HasWarning(bad.warnings, "'abs'"), "unused materials are not reported on");
}

HOLLOW_TEST(ModelLoader_NeverFailsBecauseOfALibraryButSaysWhatItSkipped) {
    Tree tree;
    tree.Add("a.obj", "mtllib ../../outside.mtl missing.mtl binary.mtl broken.mtl ok.mtl\nusemtl x\n" + kOneTriangle + "f 1 2 3\n");
    tree.Add("binary.mtl", std::string("newmtl x\0Kd 1 0 0\n", 18));
    tree.Add("broken.mtl", std::string("\xFF\xFE" "n\0e\0", 6));
    tree.Add("ok.mtl", "newmtl x\nKd 0.25 0.5 0.75\n");
    const ModelData model = RequireValue(tree.Load("a.obj"));
    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "one material");
    RequireEqual(model.materials[0].name, std::string("x"), "found in the last, valid library");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.25f, 0.5f, 0.75f}), "with the right color");
    RequireWarning(model.warnings, "Material library '../../outside.mtl' is not a valid asset path");
    RequireWarning(model.warnings, "Material library 'missing.mtl' could not be read");
    RequireWarning(model.warnings, "Material library 'binary.mtl' is invalid");
    RequireWarning(model.warnings, "Material library 'broken.mtl' is invalid");
    RequireWarning(model.warnings, "NUL byte");
    RequireWarning(model.warnings, "UTF-16");
    Require(!HasWarning(model.warnings, "is not defined in any loaded material library"), "x was found in the end");
}

HOLLOW_TEST(ModelLoader_FirstLibraryDefiningAMaterialWins) {
    Tree tree;
    tree.Add("m.obj", "mtllib a.mtl b.mtl\no p\nusemtl stone\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\no q\nusemtl only_b\nf 1 2 3\no r\nusemtl stone\nf 1 3 2\n");
    tree.Add("a.mtl", "newmtl stone\nKd 0.1 0.1 0.1\n");
    tree.Add("b.mtl", "newmtl stone\nKd 0.9 0.9 0.9\nnewmtl only_b\nKd 0.5 0.5 0.5\n");
    const ModelData model = RequireValue(tree.Load("m.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(3), "three parts");
    RequireEqual(model.materials.size(), static_cast<std::size_t>(2), "two distinct materials in use");
    RequireEqual(model.materials[0].name, std::string("stone"), "in order of first use");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{0.1f, 0.1f, 0.1f}), "library a wins");
    RequireEqual(model.materials[1].name, std::string("only_b"), "second");
    RequireEqual(model.parts[0].materialIndex, static_cast<std::size_t>(0), "p uses stone");
    RequireEqual(model.parts[1].materialIndex, static_cast<std::size_t>(1), "q uses only_b");
    RequireEqual(model.parts[2].materialIndex, static_cast<std::size_t>(0), "r shares stone with p");
    // Unused materials of a library never reach the model.
    Tree unused;
    unused.Add("m.obj", "mtllib l.mtl\nusemtl a\n" + kOneTriangle + "f 1 2 3\n");
    unused.Add("l.mtl", "newmtl a\nnewmtl b\nnewmtl c\n");
    RequireEqual(RequireValue(unused.Load("m.obj")).materials.size(), static_cast<std::size_t>(1), "only what the parts use");
}

HOLLOW_TEST(ModelLoader_ReportsAMissingMaterialOncePerNameWhateverTheNumberOfParts) {
    Tree tree;
    std::string text = kOneTriangle;
    for (int i = 1; i <= 5; ++i) {
        text += "o p" + std::to_string(i) + "\nusemtl ghost\nf 1 2 3\n";
    }
    text += "o other\nusemtl phantom\nf 1 2 3\n";
    tree.Add("g.obj", text);
    const ModelData model = RequireValue(tree.Load("g.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(6), "six parts");
    RequireEqual(model.materials.size(), static_cast<std::size_t>(1), "all of them share the default material");
    std::size_t reports = 0;
    for (const std::string& warning : model.warnings) {
        if (warning.find("is not defined in any loaded material library") != std::string::npos) {
            ++reports;
        }
    }
    RequireEqual(reports, static_cast<std::size_t>(2), "one report per missing name");
    RequireWarning(model.warnings, "Material 'ghost' (used by 'p1', 'p2', 'p3' and 2 more) is not defined in any loaded material library "
        "(the OBJ declares no material library); the default material is used.");
    RequireWarning(model.warnings, "Material 'phantom' (used by 'other') is not defined");
}

HOLLOW_TEST(ModelLoader_BoundsTheNumberOfWarnings) {
    Tree tree;
    std::string text = kOneTriangle;
    for (int i = 0; i < 300; ++i) {
        text += "o p" + std::to_string(i) + "\nusemtl m" + std::to_string(i) + "\nf 1 2 3\n";
    }
    tree.Add("many.obj", text);
    const ModelData model = RequireValue(tree.Load("many.obj"));
    RequireEqual(model.parts.size(), static_cast<std::size_t>(300), "all parts load");
    // Two notes from the parser (generated normals, default texture coordinates) + 300 missing
    // materials = 302 warnings; 256 are kept and the rest is summarized.
    RequireEqual(model.warnings.size(), static_cast<std::size_t>(257), "256 warnings and the summary");
    RequireEqual(model.warnings.back(), std::string("46 further warnings were suppressed."), "the summary");
}

HOLLOW_TEST(ModelLoader_AcceptsTheExtensionInAnyCase) {
    Tree tree;
    tree.Add("UPPER.OBJ", kOneTriangle + "f 1 2 3\n");
    tree.Add("Mixed.Obj", kOneTriangle + "f 1 2 3\n");
    RequireEqual(RequireValue(tree.Load("UPPER.OBJ")).TriangleCount(), static_cast<std::size_t>(1), "UPPER.OBJ");
    RequireEqual(RequireValue(tree.Load("Mixed.Obj")).source, std::string("Mixed.Obj"), "the original case is kept");
    // A directory is not a model.
    std::filesystem::create_directories(tree.directory.Path() / "dir.obj");
    RequireError(tree.Load("dir.obj"), ErrorCode::InvalidArgument, "not a regular file");
}

HOLLOW_TEST(ModelLoader_LoadingTwiceGivesIdenticalData) {
    const ModelData first = RequireValue(LoadFixture("cube.obj"));
    const ModelData second = RequireValue(LoadFixture("cube.obj"));
    RequireEqual(first.parts.size(), second.parts.size(), "parts");
    Require(SameMesh(first.parts[0].mesh, second.parts[0].mesh), "bit-identical meshes");
    RequireEqual(first.warnings == second.warnings, true, "same warnings");
    RequireEqual(first.materials.size(), second.materials.size(), "materials");
    RequireEqual(first.materials[0].diffuseTexture, second.materials[0].diffuseTexture, "same texture reference");
}

// ------------------------------------------------------- generated inputs and properties ----

namespace {

// Deterministic source of randomness for the generated inputs below: every run of the suite sees
// exactly the same files - on every compiler and standard library, because only the raw output of
// std::mt19937 (fully specified by the standard) is used, never std::*_distribution, whose results
// differ between implementations. A failure is reproducible from the test name and the seed alone.
class Random {
public:
    explicit Random(std::uint32_t seed) : engine_(seed) {}

    std::size_t Below(std::size_t bound) {
        return bound <= 1 ? 0 : static_cast<std::size_t>(engine_()) % bound;
    }
    bool Chance(std::size_t oneIn) { return Below(oneIn) == 0; }
    double Between(double low, double high) {
        const double unit = static_cast<double>(engine_() >> 8) / 16777216.0; // 24 random bits in [0, 1)
        return low + (high - low) * unit;
    }
    template <typename T>
    const T& Pick(const std::vector<T>& items) { return items[Below(items.size())]; }

private:
    std::mt19937 engine_;
};

std::vector<std::string> SplitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::string current;
    for (const char c : text) {
        if (c == '\n') {
            lines.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        lines.push_back(current);
    }
    return lines;
}

std::string JoinLines(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line;
        text.push_back('\n');
    }
    return text;
}

// Damages a text file the way real files get damaged - and a few ways they never do.
std::string Damage(std::string text, Random& random, int rounds) {
    static const std::vector<std::string> kTokens{"0", "-0", "1", "-1", "2", "1e38", "-1e38", "3.5e38", "1e-45", "nan",
        "inf", "-inf", "99999999999", "-99999999999", "2147483648", "4294967296", "9223372036854775807",
        "-9223372036854775808", "1/", "/", "//", "1//", "//1", "/1/1", "1/2/3/4", "a", "\\", "#", "+", "-", ".", "e"};
    static const std::vector<std::string> kKeywords{"v ", "vt ", "vn ", "f ", "o ", "g ", "usemtl ", "mtllib ", "s ",
        "l ", "p ", "newmtl ", "Kd ", "map_Kd ", "Ks ", "illum "};
    for (int round = 0; round < rounds; ++round) {
        switch (random.Below(11)) {
        case 0: // overwrite a byte with a printable character
            if (!text.empty()) {
                text[random.Below(text.size())] = static_cast<char>(32 + random.Below(95));
            }
            break;
        case 1: // delete a span
            if (!text.empty()) {
                text.erase(random.Below(text.size()), 1 + random.Below(20));
            }
            break;
        case 2: // insert a copy of a span from elsewhere
            if (!text.empty()) {
                const std::string span = text.substr(random.Below(text.size()), 1 + random.Below(30));
                text.insert(random.Below(text.size() + 1), span);
            }
            break;
        case 3: { // duplicate a line
            std::vector<std::string> lines = SplitLines(text);
            if (!lines.empty()) {
                const std::size_t at = random.Below(lines.size());
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(at), lines[at]);
                text = JoinLines(lines);
            }
            break;
        }
        case 4: { // delete a line
            std::vector<std::string> lines = SplitLines(text);
            if (!lines.empty()) {
                lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(random.Below(lines.size())));
                text = JoinLines(lines);
            }
            break;
        }
        case 5: { // swap two lines
            std::vector<std::string> lines = SplitLines(text);
            if (lines.size() > 1) {
                std::swap(lines[random.Below(lines.size())], lines[random.Below(lines.size())]);
                text = JoinLines(lines);
            }
            break;
        }
        case 6: { // replace a token with a nasty one
            std::vector<std::string> lines = SplitLines(text);
            if (!lines.empty()) {
                std::string& line = lines[random.Below(lines.size())];
                if (!line.empty()) {
                    const std::size_t start = random.Below(line.size());
                    const std::size_t end = line.find(' ', start);
                    line.replace(start, end == std::string::npos ? std::string::npos : end - start, random.Pick(kTokens));
                }
                text = JoinLines(lines);
            }
            break;
        }
        case 7: // truncate
            if (!text.empty()) {
                text.resize(random.Below(text.size()));
            }
            break;
        case 8: { // insert a hostile byte
            static const std::vector<char> kBytes{'\0', '\x01', '\x7F', static_cast<char>(0x80), static_cast<char>(0xFF),
                static_cast<char>(0xEF), static_cast<char>(0xBB), static_cast<char>(0xBF), '\r', '\n', '\t', '\\', '#'};
            text.insert(random.Below(text.size() + 1), 1, random.Pick(kBytes));
            break;
        }
        case 9: // insert a line that starts with a keyword
            text.insert(random.Below(text.size() + 1), "\n" + random.Pick(kKeywords) + random.Pick(kTokens) + " " + random.Pick(kTokens) + "\n");
            break;
        default: // append a token at the end of a line
            if (!text.empty()) {
                const std::size_t at = text.find('\n', random.Below(text.size()));
                text.insert(at == std::string::npos ? text.size() : at, " " + random.Pick(kTokens));
            }
            break;
        }
    }
    return text;
}

std::size_t PhysicalLineCount(const std::string& text) {
    std::size_t lines = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\n' || (text[i] == '\r' && !(i + 1 < text.size() && text[i + 1] == '\n'))) {
            ++lines;
        }
    }
    if (!text.empty() && text.back() != '\n' && text.back() != '\r') {
        ++lines;
    }
    return lines;
}

bool IsFinite3(const std::array<float, 3>& value) {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

bool HasNegativeZero(const ColoredVertex& vertex) {
    const auto negativeZero = [](float value) { return value == 0.0f && std::signbit(value); };
    return negativeZero(vertex.position[0]) || negativeZero(vertex.position[1]) || negativeZero(vertex.position[2])
        || negativeZero(vertex.normal[0]) || negativeZero(vertex.normal[1]) || negativeZero(vertex.normal[2])
        || negativeZero(vertex.uv[0]) || negativeZero(vertex.uv[1]);
}

// What every successful parse promises, whatever the input was.
void CheckObjInvariants(const ObjModel& model, const ObjOptions& options, const std::string& label) {
    Require(!model.parts.empty(), label + ": a successful parse has a part");
    std::set<std::pair<std::string, std::string>> identities;
    std::size_t triangles = 0;
    for (const ObjPart& part : model.parts) {
        Require(identities.insert({part.name, part.materialName}).second, label + ": two parts with the same name and material");
        RequireOk(ValidateMeshData(part.mesh));
        Require(part.mesh.TriangleCount() > 0, label + ": a part has triangles");
        for (const ColoredVertex& vertex : part.mesh.vertices) {
            Require(IsFinite3(vertex.position) && IsFinite3(vertex.normal), label + ": finite positions and normals");
            Require(std::isfinite(vertex.uv[0]) && std::isfinite(vertex.uv[1]), label + ": finite texture coordinates");
            RequireEqual(vertex.color, (std::array<float, 4>{1.0f, 1.0f, 1.0f, 1.0f}), label + ": white vertex color");
            Require(!HasNegativeZero(vertex), label + ": -0 never appears in a vertex");
        }
        for (std::size_t t = 0; t < part.mesh.TriangleCount(); ++t) {
            Require(Length(FrontNormal(part.mesh, t)) > 0.5, label + ": every triangle has an area");
        }
        triangles += part.mesh.TriangleCount();
    }
    RequireEqual(triangles, model.stats.triangles, label + ": the statistics count the triangles");
    Require(model.warnings.size() <= options.limits.maxWarnings + 1, label + ": the warnings are bounded");
    Require(model.materialLibraries.size() <= 64, label + ": the libraries are bounded");
}

void CheckObjError(const Error& error, const std::string& text, const std::string& label) {
    Require(error.code == ErrorCode::CorruptData || error.code == ErrorCode::ResourceLimit || error.code == ErrorCode::Unsupported,
        label + ": an unexpected error code: " + error.Describe());
    Require(!error.message.empty(), label + ": the error says nothing");
    if (error.message.rfind("OBJ line ", 0) == 0) {
        const std::size_t line = static_cast<std::size_t>(std::stoull(error.message.substr(9)));
        Require(line >= 1 && line <= PhysicalLineCount(text), label + ": the error names line " + std::to_string(line)
            + " of a file with " + std::to_string(PhysicalLineCount(text)) + " lines: " + error.message);
    }
}

void CheckMtlInvariants(const MtlLibrary& library, const MtlLimits& limits, const std::string& label) {
    std::set<std::string> names;
    for (const MtlMaterial& material : library.materials) {
        Require(!material.name.empty(), label + ": materials have names");
        Require(names.insert(material.name).second, label + ": material names are unique");
        for (const float component : material.diffuse) {
            Require(std::isfinite(component) && component >= 0.0f && component <= 1.0f, label + ": Kd stays within [0, 1]");
        }
        Require(material.diffuseTexture.find_first_of(std::string("\r\n\0", 3)) == std::string::npos, label + ": clean texture names");
    }
    Require(library.warnings.size() <= limits.maxWarnings + 1, label + ": the warnings are bounded");
}

} // namespace

HOLLOW_TEST(Fuzz_DamagedObjFilesNeverCrashAndEverySuccessIsValid) {
    const std::vector<std::string> seeds{ReadFixtureText("cube.obj"), ReadFixtureText("multi_object.obj"),
        ReadFixtureText("unsupported.obj"), ReadFixtureText("negative_indices.obj"), ReadFixtureText("quad.obj"),
        ReadFixtureText("missing_normals.obj"), "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"};
    Random random(0x0B1EC7u);
    ObjOptions options;
    options.limits.maxPositions = 5000;
    options.limits.maxTriangles = 5000;
    options.limits.maxVerticesPerPart = 5000;
    std::size_t accepted = 0;
    std::size_t rejected = 0;
    for (int iteration = 0; iteration < 6000; ++iteration) {
        const std::string text = Damage(random.Pick(seeds), random, 1 + static_cast<int>(random.Below(6)));
        const std::string label = "iteration " + std::to_string(iteration);
        auto result = ParseObj(text, options);
        if (result.HasValue()) {
            ++accepted;
            CheckObjInvariants(result.Value(), options, label);
            if (iteration % 10 == 0) { // the same text must always give the same model
                auto again = ParseObj(text, options);
                Require(again.HasValue() && again.Value().parts.size() == result.Value().parts.size(), label + ": repeatable");
                for (std::size_t i = 0; i < again.Value().parts.size(); ++i) {
                    Require(SameMesh(again.Value().parts[i].mesh, result.Value().parts[i].mesh), label + ": repeatable meshes");
                }
                Require(again.Value().warnings == result.Value().warnings, label + ": repeatable warnings");
            }
        } else {
            ++rejected;
            CheckObjError(result.GetError(), text, label);
        }
    }
    // The damage must be varied enough to reach both outcomes often; otherwise the test proves little.
    Require(accepted > 600, "enough damaged files are still valid models (" + std::to_string(accepted) + ")");
    Require(rejected > 600, "enough damaged files are rejected (" + std::to_string(rejected) + ")");
}

HOLLOW_TEST(Fuzz_DamagedMaterialLibrariesNeverCrashAndEverySuccessIsValid) {
    const std::vector<std::string> seeds{ReadFixtureText("cube.mtl"), ReadFixtureText("multi.mtl"), ReadFixtureText("unsupported.mtl"),
        ReadFixtureText("missing_texture.mtl"),
        "newmtl a\nKd 0.1 0.2 0.3\nmap_Kd -s 1 1 1 -o 0 0 0 tex.png\nnewmtl b\nKd 0.5\nKs 1 1 1\nillum 2\n"};
    Random random(0x4D544Cu);
    MtlLimits limits;
    limits.maxMaterials = 50;
    std::size_t accepted = 0;
    std::size_t rejected = 0;
    for (int iteration = 0; iteration < 6000; ++iteration) {
        const std::string text = Damage(random.Pick(seeds), random, 1 + static_cast<int>(random.Below(6)));
        const std::string label = "iteration " + std::to_string(iteration);
        auto result = ParseMtl(text, limits);
        if (result.HasValue()) {
            ++accepted;
            CheckMtlInvariants(result.Value(), limits, label);
        } else {
            ++rejected;
            const Error& error = result.GetError();
            Require(error.code == ErrorCode::CorruptData || error.code == ErrorCode::ResourceLimit || error.code == ErrorCode::Unsupported,
                label + ": an unexpected error code: " + error.Describe());
            Require(!error.message.empty(), label + ": the error says nothing");
        }
    }
    // A library tolerates nearly everything: the rare failures are NUL bytes, UTF-16 marks and limits.
    Require(accepted > 5000, "most damaged libraries are still readable (" + std::to_string(accepted) + ")");
    Require(rejected > 10, "binary damage is rejected (" + std::to_string(rejected) + ")");
}

namespace {

// A random OBJ-like file: mostly sensible statements, some nonsense. Indices follow the counts
// defined so far (so many faces are valid) but can also be wrong.
std::string RandomObjText(Random& random) {
    std::string text;
    std::size_t positions = 0;
    std::size_t texCoords = 0;
    std::size_t normals = 0;
    const auto number = [&]() {
        switch (random.Below(8)) {
        case 0: return std::string("0");
        case 1: return std::string("1");
        case 2: return std::to_string(random.Between(-3.0, 3.0));
        case 3: return std::to_string(random.Between(-1.0e6, 1.0e6));
        case 4: return std::string("1e30");
        default: return std::to_string(random.Between(-1.0, 1.0));
        }
    };
    const auto index = [&](std::size_t count) {
        if (count == 0 || random.Chance(250)) {
            return std::to_string(static_cast<long long>(random.Below(8)) - 3); // possibly out of range, 0 or negative
        }
        const long long value = static_cast<long long>(random.Below(count)) + 1;
        return std::to_string(random.Chance(4) ? value - static_cast<long long>(count) - 1 : value);
    };
    // Enough definitions that most faces below are valid.
    for (int i = 0; i < 3; ++i) {
        text += "v " + number() + " " + number() + " " + number() + "\n";
    }
    text += "vt " + number() + " " + number() + "\nvn " + number() + " " + number() + " " + number() + "\n";
    positions = 3;
    texCoords = 1;
    normals = 1;
    const std::size_t statements = 5 + random.Below(60);
    for (std::size_t i = 0; i < statements; ++i) {
        switch (random.Below(14)) {
        case 0: case 1: case 2:
            text += "v " + number() + " " + number() + " " + number() + (random.Chance(8) ? " 1" : "") + "\n";
            ++positions;
            break;
        case 3:
            text += "vt " + number() + (random.Chance(3) ? "" : " " + number()) + "\n";
            ++texCoords;
            break;
        case 4:
            text += "vn " + number() + " " + number() + " " + number() + "\n";
            ++normals;
            break;
        case 5: case 6: case 7: case 8: case 9: {
            text += "f";
            const std::size_t corners = 3 + random.Below(4);
            const std::size_t form = random.Below(4);
            for (std::size_t c = 0; c < corners; ++c) {
                text += " " + index(positions);
                if (form == 1) {
                    text += "/" + index(texCoords);
                } else if (form == 2) {
                    text += "//" + index(normals);
                } else if (form == 3) {
                    text += "/" + index(texCoords) + "/" + index(normals);
                }
            }
            text += "\n";
            break;
        }
        case 10: text += (random.Chance(2) ? "o " : "g ") + std::string(1, static_cast<char>('a' + random.Below(3))) + "\n"; break;
        case 11: text += "usemtl m" + std::to_string(random.Below(3)) + "\n"; break;
        case 12: text += random.Pick(std::vector<std::string>{"mtllib a.mtl\n", "s 1\n", "s off\n", "l 1 2\n", "# note\n", "\n"}); break;
        default: text += "weird " + number() + "\n"; break;
        }
    }
    return text;
}

} // namespace

HOLLOW_TEST(Fuzz_RandomStatementStreamsNeverCrashAndEverySuccessIsValid) {
    Random random(0xF00DF00Du);
    ObjOptions options;
    std::size_t accepted = 0;
    std::size_t rejected = 0;
    for (int iteration = 0; iteration < 6000; ++iteration) {
        const std::string text = RandomObjText(random);
        const std::string label = "iteration " + std::to_string(iteration);
        auto result = ParseObj(text, options);
        if (result.HasValue()) {
            ++accepted;
            CheckObjInvariants(result.Value(), options, label);
        } else {
            ++rejected;
            CheckObjError(result.GetError(), text, label);
        }
    }
    Require(accepted > 600, "enough random files are valid models (" + std::to_string(accepted) + ")");
    Require(rejected > 600, "enough random files are rejected (" + std::to_string(rejected) + ")");
}

HOLLOW_TEST(Property_RandomPolygonsKeepTheirOrientationWhateverTheirPlane) {
    // Convex polygons on random planes, written counter-clockwise around a random axis n as OBJ
    // files are. Wherever the plane faces, the imported triangles must turn toward the converted
    // axis (n.x, n.y, -n.z) - the whole handedness conversion in one property.
    Random random(0x91A9E5u);
    for (int iteration = 0; iteration < 400; ++iteration) {
        Vec axis{random.Between(-1.0, 1.0), random.Between(-1.0, 1.0), random.Between(-1.0, 1.0)};
        const double axisLength = Length(axis);
        if (axisLength < 0.2) {
            continue;
        }
        axis = {axis.x / axisLength, axis.y / axisLength, axis.z / axisLength};
        const Vec helper = std::abs(axis.x) < 0.8 ? Vec{1.0, 0.0, 0.0} : Vec{0.0, 1.0, 0.0};
        Vec u = Cross(axis, helper);
        const double uLength = Length(u);
        u = {u.x / uLength, u.y / uLength, u.z / uLength};
        const Vec w = Cross(axis, u); // (u, w, axis) is right-handed, so angles grow counter-clockwise around axis

        const std::size_t corners = 3 + random.Below(6);
        const Vec center{random.Between(-5.0, 5.0), random.Between(-5.0, 5.0), random.Between(-5.0, 5.0)};
        const double radius = random.Between(0.5, 4.0);
        char buffer[160];
        std::string text;
        std::string face = "f";
        for (std::size_t c = 0; c < corners; ++c) {
            const double angle = 6.283185307179586 * (static_cast<double>(c) + random.Between(-0.2, 0.2)) / static_cast<double>(corners);
            const Vec p{center.x + radius * (std::cos(angle) * u.x + std::sin(angle) * w.x),
                center.y + radius * (std::cos(angle) * u.y + std::sin(angle) * w.y),
                center.z + radius * (std::cos(angle) * u.z + std::sin(angle) * w.z)};
            std::snprintf(buffer, sizeof buffer, "v %.9g %.9g %.9g\n", p.x, p.y, p.z);
            text += buffer;
            face += " " + std::to_string(c + 1);
        }
        const ObjModel model = Parse(text + face + "\n");
        const MeshData& mesh = OnlyPart(model).mesh;
        const std::string label = "polygon " + std::to_string(iteration) + " (" + std::to_string(corners) + " corners)";
        RequireEqual(mesh.TriangleCount(), corners - 2, label + ": a fan of n - 2 triangles");
        // Corners shared by the fan's triangles are stored once when their flat normals agree to the
        // last bit (always for axis-aligned polygons); a plane tilted at an arbitrary angle may leave
        // the normals one rounding step apart, which then makes separate vertices - never fewer than
        // one per corner and never more than three per triangle.
        Require(mesh.vertices.size() >= corners && mesh.vertices.size() <= 3 * (corners - 2),
            label + ": vertex count " + std::to_string(mesh.vertices.size()));
        Require(!HasWarning(model.warnings, "concave"), label + ": a convex polygon is not reported: " + AllWarnings(model.warnings));
        const Vec expected{axis.x, axis.y, -axis.z};
        for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
            const Vec front = FrontNormal(mesh, t);
            Require(Dot(front, expected) > 0.999, label + ": triangle " + std::to_string(t) + " turns toward the converted axis (dot "
                + std::to_string(Dot(front, expected)) + ")");
        }
        for (const ColoredVertex& vertex : mesh.vertices) {
            Require(Dot(NormalOf(vertex), expected) > 0.999, label + ": the generated normal is the converted axis");
        }
    }
}

namespace {

// The same random model written with absolute indices and with relative (negative) ones.
std::pair<std::string, std::string> RandomModelInBothIndexStyles(Random& random) {
    std::string absolute;
    std::string relative;
    std::size_t positions = 0;
    std::size_t texCoords = 0;
    std::size_t normals = 0;
    const auto both = [&](const std::string& line) {
        absolute += line;
        relative += line;
    };
    const auto number = [&]() { return std::to_string(random.Between(-4.0, 4.0)); };
    const std::size_t statements = 8 + random.Below(40);
    for (std::size_t i = 0; i < statements; ++i) {
        const std::size_t kind = random.Below(8);
        if (kind == 0 || positions < 3) {
            both("v " + number() + " " + number() + " " + number() + "\n");
            ++positions;
        } else if (kind == 1) {
            both("vt " + number() + " " + number() + "\n");
            ++texCoords;
        } else if (kind == 2) {
            both("vn " + number() + " " + number() + " " + number() + "\n");
            ++normals;
        } else if (kind == 3) {
            both("usemtl m" + std::to_string(random.Below(2)) + "\n");
        } else {
            std::size_t form = random.Below(4);
            if ((form == 1 || form == 3) && texCoords == 0) {
                form -= 1;
            }
            if ((form == 2 || form == 3) && normals == 0) {
                form = form == 3 ? 1 : 0;
                if (form == 1 && texCoords == 0) {
                    form = 0;
                }
            }
            std::string a = "f";
            std::string r = "f";
            const std::size_t corners = 3 + random.Below(3);
            for (std::size_t c = 0; c < corners; ++c) {
                const std::size_t p = 1 + random.Below(positions);
                a += " " + std::to_string(p);
                r += " -" + std::to_string(positions + 1 - p);
                if (form == 1 || form == 3) {
                    const std::size_t t = 1 + random.Below(texCoords);
                    a += "/" + std::to_string(t);
                    r += "/-" + std::to_string(texCoords + 1 - t);
                }
                if (form == 2 || form == 3) {
                    const std::size_t n = 1 + random.Below(normals);
                    a += std::string(form == 2 ? "//" : "/") + std::to_string(n);
                    r += std::string(form == 2 ? "//" : "/") + "-" + std::to_string(normals + 1 - n);
                }
            }
            absolute += a + "\n";
            relative += r + "\n";
        }
    }
    return {absolute, relative};
}

} // namespace

HOLLOW_TEST(Property_RelativeAndAbsoluteIndicesAlwaysMeanTheSame) {
    Random random(0x1DE7E5u);
    std::size_t compared = 0;
    for (int iteration = 0; iteration < 500; ++iteration) {
        const auto [absolute, relative] = RandomModelInBothIndexStyles(random);
        auto a = ParseObj(absolute);
        auto r = ParseObj(relative);
        const std::string label = "model " + std::to_string(iteration);
        RequireEqual(a.HasValue(), r.HasValue(), label + ": both styles succeed or both fail\n" + absolute + "----\n" + relative);
        if (!a.HasValue()) {
            RequireEqual(a.GetError().message, r.GetError().message, label + ": the same failure");
            continue;
        }
        ++compared;
        RequireEqual(a.Value().parts.size(), r.Value().parts.size(), label + ": part count");
        for (std::size_t i = 0; i < a.Value().parts.size(); ++i) {
            Require(SameMesh(a.Value().parts[i].mesh, r.Value().parts[i].mesh), label + ": identical meshes in part " + std::to_string(i));
            RequireEqual(a.Value().parts[i].materialName, r.Value().parts[i].materialName, label + ": same material");
        }
        Require(a.Value().warnings == r.Value().warnings, label + ": identical warnings");
        CheckObjInvariants(a.Value(), ObjOptions{}, label);
    }
    Require(compared > 300, "enough generated models are valid (" + std::to_string(compared) + ")");
}

HOLLOW_TEST(Property_LineEndingsAndBlanksNeverChangeTheModel) {
    Random random(0xB1A4C5u);
    std::size_t compared = 0;
    for (int iteration = 0; iteration < 300; ++iteration) {
        const std::string original = RandomModelInBothIndexStyles(random).first;
        auto baseline = ParseObj(original);
        if (!baseline.HasValue()) {
            continue;
        }
        ++compared;
        // Rewrite every line: other line terminators, blanks at both ends, doubled separators and a
        // trailing comment - none of which may change a single vertex, index or warning.
        const std::vector<std::string> terminators{"\n", "\r\n", "\r"};
        const std::string terminator = random.Pick(terminators);
        std::string rewritten;
        for (const std::string& line : SplitLines(original)) {
            std::string out = random.Chance(2) ? "\t " : "";
            for (const char c : line) {
                out += c == ' ' && random.Chance(2) ? std::string(" \t ") : std::string(1, c);
            }
            if (random.Chance(2)) {
                out += "  # comment";
            }
            rewritten += out + terminator;
        }
        auto again = ParseObj(rewritten);
        const std::string label = "model " + std::to_string(iteration);
        Require(again.HasValue(), label + ": still parses: " + (again.HasValue() ? "" : again.GetError().message));
        RequireEqual(again.Value().parts.size(), baseline.Value().parts.size(), label + ": part count");
        for (std::size_t i = 0; i < baseline.Value().parts.size(); ++i) {
            Require(SameMesh(again.Value().parts[i].mesh, baseline.Value().parts[i].mesh), label + ": identical meshes");
        }
        Require(again.Value().warnings == baseline.Value().warnings, label + ": identical warnings");
    }
    Require(compared > 150, "enough generated models are valid (" + std::to_string(compared) + ")");
}

// ----------------------------------------------------------------- the shipped model --------

namespace {

// Every directed edge of a closed, consistently oriented surface occurs exactly once, together with
// its reverse: no holes, no flipped triangles, no T-junctions. Positions are compared exactly (the
// file writes shared corners with identical text).
void RequireClosedOrientedSurface(const MeshData& mesh, std::string_view label) {
    using Point = std::array<float, 3>;
    std::map<std::pair<Point, Point>, int> edges;
    for (std::size_t t = 0; t < mesh.TriangleCount(); ++t) {
        for (std::size_t k = 0; k < 3; ++k) {
            const Point a = mesh.vertices[mesh.indices[t * 3 + k]].position;
            const Point b = mesh.vertices[mesh.indices[t * 3 + (k + 1) % 3]].position;
            ++edges[{a, b}];
        }
    }
    for (const auto& [edge, count] : edges) {
        Require(count == 1, std::string(label) + ": a directed edge is used " + std::to_string(count) + " times");
        Require(edges.count({edge.second, edge.first}) == 1, std::string(label) + ": an edge has no opposite edge (open or inconsistent surface)");
    }
}

} // namespace

HOLLOW_TEST(Obelisk_ShippedModelIsCleanClosedAndFacesOutward) {
    const AssetResolver resolver = RequireValue(AssetResolver::Create(TestAssetsDirectory()));
    const ModelData model = RequireValue(LoadModelData(resolver, Path("Models/hollow_obelisk.obj")));
    // The shipped asset uses only what the engine understands: nothing is ignored, nothing generated.
    RequireNoWarnings(model.warnings);
    RequireEqual(model.stats.generatedNormals, static_cast<std::size_t>(0), "the file carries all its normals");
    RequireEqual(model.stats.defaultedTexCoords, static_cast<std::size_t>(0), "and all its texture coordinates");
    RequireEqual(model.stats.degenerateTriangles, static_cast<std::size_t>(0), "and no degenerate triangle");

    const std::vector<std::string> names{"plinth", "step", "shaft", "cap"};
    const std::vector<std::size_t> vertexCounts{24, 24, 24, 16};
    const std::vector<std::size_t> triangleCounts{12, 12, 12, 6};
    RequireEqual(model.parts.size(), names.size(), "four parts");
    for (std::size_t i = 0; i < names.size(); ++i) {
        const ModelPartData& part = model.parts[i];
        RequireEqual(part.name, names[i], "part name");
        RequireEqual(part.mesh.vertices.size(), vertexCounts[i], "vertices of " + names[i]);
        RequireEqual(part.mesh.TriangleCount(), triangleCounts[i], "triangles of " + names[i]);
        RequireOk(ValidateMeshData(part.mesh));
        RequireNormalsAgreeWithWinding(part.mesh, names[i]);
        RequireClosedOrientedSurface(part.mesh, names[i]);
        // Every part is convex, so "outward" is "away from any interior point", e.g. the centre of its bounds.
        const Vec center{(part.bounds.min.x + part.bounds.max.x) / 2.0, (part.bounds.min.y + part.bounds.max.y) / 2.0,
            (part.bounds.min.z + part.bounds.max.z) / 2.0};
        for (std::size_t t = 0; t < part.mesh.TriangleCount(); ++t) {
            const Vec corner = PositionOf(part.mesh.vertices[part.mesh.indices[t * 3]]);
            Require(Dot(FrontNormal(part.mesh, t), Sub(corner, center)) > 0.0,
                names[i] + ": triangle " + std::to_string(t) + " faces the inside of its solid");
        }
        for (const ColoredVertex& vertex : part.mesh.vertices) {
            Require(vertex.uv[0] >= 0.0f && vertex.uv[0] <= 3.0f, names[i] + ": u within the expected tiling");
            Require(vertex.uv[1] >= -2.0f && vertex.uv[1] <= 1.0f, names[i] + ": v (flipped to the engine's orientation) within range");
        }
    }
    RequireEqual(model.VertexCount(), static_cast<std::size_t>(88), "total vertices");
    RequireEqual(model.TriangleCount(), static_cast<std::size_t>(42), "total triangles - a small model");

    // Dimensions: 2.2 m square plinth, 3.9 m tall, standing on y = 0 with its centre on the Y axis.
    RequireEqual(model.bounds.min.x, -1.1f, "min x");
    RequireEqual(model.bounds.max.x, 1.1f, "max x");
    RequireEqual(model.bounds.min.y, 0.0f, "rests on y = 0");
    RequireEqual(model.bounds.max.y, 3.9f, "3.9 m tall");
    RequireEqual(model.bounds.min.z, -1.1f, "min z");
    RequireEqual(model.bounds.max.z, 1.1f, "max z");
    RequireEqual(model.parts[3].bounds.min.y, 3.3f, "the cap starts where the shaft ends");
    RequireEqual(model.parts[2].bounds.max.y, 3.3f, "the shaft ends where the cap starts");

    // Two materials, both textured with the one stone image that ships next to the model.
    RequireEqual(model.materials.size(), static_cast<std::size_t>(2), "two materials");
    RequireEqual(model.materials[0].name, std::string("obelisk_stone"), "first material");
    RequireEqual(model.materials[0].diffuse, (std::array<float, 3>{1.0f, 1.0f, 1.0f}), "plain stone");
    RequireEqual(model.materials[1].name, std::string("obelisk_capstone"), "second material");
    RequireEqual(model.materials[1].diffuse, (std::array<float, 3>{1.0f, 0.86f, 0.5f}), "warm cap");
    for (std::size_t i = 0; i < 2; ++i) {
        RequireEqual(model.materials[i].diffuseTexture, std::string("Textures/hollow_stone.png"), "shared texture path");
    }
    RequireEqual(model.parts[0].materialIndex, static_cast<std::size_t>(0), "plinth is stone");
    RequireEqual(model.parts[1].materialIndex, static_cast<std::size_t>(0), "step is stone");
    RequireEqual(model.parts[2].materialIndex, static_cast<std::size_t>(0), "shaft is stone");
    RequireEqual(model.parts[3].materialIndex, static_cast<std::size_t>(1), "cap is the capstone");

    // The texture exists and is a complete PNG.
    const AssetPath texture = Path(model.materials[0].diffuseTexture);
    const std::vector<std::uint8_t> bytes = ReadAllBytes(RequireValue(resolver.ResolveFile(texture)));
    Require(bytes.size() > 8 && bytes[1] == 'P' && bytes[2] == 'N' && bytes[3] == 'G', "a PNG file");
    RequireOk(VerifyImageContainer(bytes));
}

int main(int argc, char** argv) {
    return hollow::test::RunAll("HollowMeshTests", argc, argv);
}
