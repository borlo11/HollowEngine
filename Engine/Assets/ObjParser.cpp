#include "Engine/Assets/ObjParser.h"

#include "Engine/Assets/TextScan.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <unordered_map>
#include <utility>

namespace hollow {
namespace {

using textscan::ParseFloat;
using textscan::ParseInteger;

constexpr std::size_t kMaxMaterialLibraries = 64;
constexpr std::size_t kMaxKeywordLength = 32;
// Triangles whose two edges at the first corner enclose a smaller angle (by its sine) than this
// are treated as having no area. 1e-10 is far below any real sliver and far above double rounding.
constexpr double kMinEdgeAngleSine = 1.0e-10;
// A statement is split into at most this many tokens (more than any statement the parser reads can
// legitimately have), so that one huge line cannot make the token list as large as the file. An
// unsupported statement may be longer (a polyline "l" often is) and is simply ignored.
constexpr std::size_t kMinTokenCap = 4096;
constexpr std::size_t kMaxTokenCap = 1u << 20;

struct NormalEntry {
    std::array<float, 3> value{}; // normalized and already converted to the engine's handedness
    bool usable = false;          // false for a zero-length "vn"
};

// One corner of a face after its references were resolved, in engine space.
struct Corner {
    std::array<float, 3> position{};
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    bool hasUv = false;
    std::array<float, 2> uv{};
    bool hasNormal = false;
    std::array<float, 3> normal{};
};

struct CornerReference {
    long long position = 0;
    long long uv = 0;
    long long normal = 0;
    bool hasUv = false;
    bool hasNormal = false;
};

using VertexKey = std::array<std::uint32_t, 11>;

struct VertexKeyHash {
    std::size_t operator()(const VertexKey& key) const noexcept {
        std::uint64_t hash = 1469598103934665603ull; // FNV-1a over the 32-bit words
        for (const std::uint32_t word : key) {
            hash ^= word;
            hash *= 1099511628211ull;
        }
        return static_cast<std::size_t>(hash ^ (hash >> 29));
    }
};

[[nodiscard]] std::uint32_t Bits(float value) noexcept {
    return std::bit_cast<std::uint32_t>(value);
}

// Every vertex component is stored with +0 instead of -0: the two are the same number, must make
// the same vertex, and a negated 0 (the Z flip) should not show up as "-0" in dumps and diffs.
[[nodiscard]] float NoNegativeZero(float value) noexcept {
    return value == 0.0f ? 0.0f : value;
}

struct PartBuilder {
    ObjPart part;
    std::unordered_map<VertexKey, std::uint32_t, VertexKeyHash> lookup;
};

struct Note {
    std::size_t firstLine = 0;
    std::size_t count = 0;
    void Add(std::size_t line) noexcept {
        if (count == 0) {
            firstLine = line;
        }
        ++count;
    }
};

[[nodiscard]] std::string Quote(std::string_view token) {
    constexpr std::size_t kMax = 40;
    std::string text = "'";
    text.append(token.substr(0, kMax));
    if (token.size() > kMax) {
        text += "...";
    }
    text += "'";
    return text;
}

[[nodiscard]] std::string Join(const std::vector<std::string_view>& tokens, std::size_t first) {
    std::string text;
    for (std::size_t i = first; i < tokens.size(); ++i) {
        if (i != first) {
            text.push_back(' ');
        }
        text.append(tokens[i]);
    }
    return text;
}

[[nodiscard]] Error Fail(std::size_t line, const std::string& message,
        ErrorCode code = ErrorCode::CorruptData) {
    return MakeError(code, "OBJ line " + std::to_string(line) + ": " + message);
}

[[nodiscard]] std::string Count(std::size_t count, const char* singular, const char* plural) {
    return std::to_string(count) + " " + (count == 1 ? singular : plural);
}

// Zero-based index for a one-based (or negative, relative) OBJ reference; nullopt when it is zero
// or outside [1, count] / [-count, -1].
[[nodiscard]] std::optional<std::size_t> ResolveIndex(long long value, std::size_t count) noexcept {
    if (value > 0) {
        if (static_cast<unsigned long long>(value) > count) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(value - 1);
    }
    if (value < 0) {
        // 0 - x in unsigned arithmetic is well defined, including for the smallest long long.
        const unsigned long long back = 0ull - static_cast<unsigned long long>(value);
        if (back > count) {
            return std::nullopt;
        }
        return count - static_cast<std::size_t>(back);
    }
    return std::nullopt;
}

// "v", "v/vt", "v//vn" or "v/vt/vn".
[[nodiscard]] bool ParseCornerToken(std::string_view token, CornerReference& reference) noexcept {
    const std::size_t firstSlash = token.find('/');
    std::string_view positionText = token.substr(0, firstSlash);
    std::string_view uvText;
    std::string_view normalText;
    bool hasSecondField = false;
    if (firstSlash != std::string_view::npos) {
        const std::string_view rest = token.substr(firstSlash + 1);
        const std::size_t secondSlash = rest.find('/');
        uvText = rest.substr(0, secondSlash);
        if (secondSlash != std::string_view::npos) {
            // "v//vn" or "v/vt/vn". A normal field that is empty ("1//", "1/2/") or that holds yet
            // another slash ("1/2/3/4") is not an integer, so ParseInteger below rejects it.
            normalText = rest.substr(secondSlash + 1);
            hasSecondField = true;
        } else if (uvText.empty()) {
            return false; // "1/"
        }
    }
    if (!ParseInteger(positionText, reference.position)) {
        return false;
    }
    if (!uvText.empty()) {
        if (!ParseInteger(uvText, reference.uv)) {
            return false;
        }
        reference.hasUv = true;
    }
    if (hasSecondField) {
        if (!ParseInteger(normalText, reference.normal)) {
            return false;
        }
        reference.hasNormal = true;
    }
    return true;
}

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

[[nodiscard]] Vec3d ToVec(const std::array<float, 3>& a) noexcept { return {a[0], a[1], a[2]}; }
[[nodiscard]] Vec3d operator-(const Vec3d& a, const Vec3d& b) noexcept { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
[[nodiscard]] Vec3d Cross(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] double Dot(const Vec3d& a, const Vec3d& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] double Length(const Vec3d& a) noexcept { return std::sqrt(Dot(a, a)); }

// False for a polygon that is not planar or not convex, i.e. one the corner fan may get wrong.
[[nodiscard]] bool IsConvexAndPlanar(const std::vector<Corner>& corners) noexcept {
    const std::size_t count = corners.size();
    Vec3d newell;
    Vec3d centroid;
    Vec3d low = ToVec(corners[0].position);
    Vec3d high = low;
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3d current = ToVec(corners[i].position);
        const Vec3d next = ToVec(corners[(i + 1) % count].position);
        newell.x += (current.y - next.y) * (current.z + next.z);
        newell.y += (current.z - next.z) * (current.x + next.x);
        newell.z += (current.x - next.x) * (current.y + next.y);
        centroid.x += current.x;
        centroid.y += current.y;
        centroid.z += current.z;
        low = {std::min(low.x, current.x), std::min(low.y, current.y), std::min(low.z, current.z)};
        high = {std::max(high.x, current.x), std::max(high.y, current.y), std::max(high.z, current.z)};
    }
    const double normalLength = Length(newell);
    if (!(normalLength > 0.0) || !std::isfinite(normalLength)) {
        return false;
    }
    const Vec3d normal{newell.x / normalLength, newell.y / normalLength, newell.z / normalLength};
    const double scale = static_cast<double>(count);
    centroid = {centroid.x / scale, centroid.y / scale, centroid.z / scale};
    const double diameter = Length(high - low);
    for (std::size_t i = 0; i < count; ++i) {
        if (std::abs(Dot(ToVec(corners[i].position) - centroid, normal)) > 1.0e-3 * diameter) {
            return false; // not planar
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3d before = ToVec(corners[(i + count - 1) % count].position);
        const Vec3d current = ToVec(corners[i].position);
        const Vec3d after = ToVec(corners[(i + 1) % count].position);
        const Vec3d incoming = current - before;
        const Vec3d outgoing = after - current;
        if (Dot(Cross(incoming, outgoing), normal) < -1.0e-9 * Length(incoming) * Length(outgoing)) {
            return false; // a reflex corner: concave
        }
    }
    return true;
}

[[nodiscard]] bool IsReadKeyword(std::string_view keyword) noexcept {
    return keyword == "v" || keyword == "vt" || keyword == "vn" || keyword == "f" || keyword == "o"
        || keyword == "g" || keyword == "usemtl" || keyword == "mtllib" || keyword == "s";
}

class Parser final {
public:
    Parser(std::string_view text, const ObjOptions& options)
        : text_(text), limits_(options.limits), importColors_(options.importVertexColors) {}

    [[nodiscard]] Result<ObjModel> Run();

private:
    [[nodiscard]] Result<void> Dispatch(std::size_t lineNumber);
    [[nodiscard]] Result<void> ParsePosition(std::size_t lineNumber);
    [[nodiscard]] Result<void> ParseTexCoord(std::size_t lineNumber);
    [[nodiscard]] Result<void> ParseNormal(std::size_t lineNumber);
    [[nodiscard]] Result<void> ParseFace(std::size_t lineNumber);
    [[nodiscard]] Result<void> EmitFace(std::size_t lineNumber);
    [[nodiscard]] Result<void> EmitTriangle(PartBuilder& part, std::size_t lineNumber,
        const Corner& a, const Corner& b, const Corner& c);
    [[nodiscard]] Result<PartBuilder*> CurrentPart(std::size_t lineNumber);
    [[nodiscard]] Result<ObjModel> Finish();
    void AddWarning(std::string message);
    void NoteUnsupported(std::string_view keyword, std::size_t lineNumber);

    std::string_view text_;
    ObjLimits limits_;
    bool importColors_ = false;

    std::vector<std::string_view> tokens_;
    std::vector<std::array<float, 3>> positions_;
    std::vector<std::array<float, 3>> positionColors_; // filled only when importing colors
    std::vector<std::array<float, 2>> texCoords_;
    std::vector<NormalEntry> normals_;
    std::vector<Corner> corners_;

    std::vector<PartBuilder> parts_;
    std::map<std::pair<std::string, std::string>, std::size_t> partIndex_;
    std::string currentName_;
    std::string currentMaterial_;
    std::optional<std::size_t> currentPart_;
    bool smoothingActive_ = false;

    std::vector<std::string> materialLibraries_;
    ObjStats stats_;
    std::vector<std::string> warnings_;
    std::size_t suppressedWarnings_ = 0;

    // Aggregated diagnostics (one warning per category instead of one per occurrence).
    std::vector<std::pair<std::string, Note>> unsupported_;
    std::size_t otherUnsupportedKeywords_ = 0;
    Note weightedPositions_;
    Note coloredPositions_;
    Note nonConvexPolygons_;
    Note degenerateTriangles_;
    Note generatedNormals_;
    Note flatInSmoothingGroup_;
    Note defaultedTexCoords_;
    Note zeroLengthNormals_;
    Note skippedLibraries_;
    std::size_t droppedParts_ = 0;
};

void Parser::AddWarning(std::string message) {
    if (warnings_.size() < limits_.maxWarnings) {
        warnings_.push_back(std::move(message));
    } else {
        ++suppressedWarnings_;
    }
}

void Parser::NoteUnsupported(std::string_view keyword, std::size_t lineNumber) {
    const std::string name(keyword.substr(0, kMaxKeywordLength));
    for (auto& [existing, note] : unsupported_) {
        if (existing == name) {
            note.Add(lineNumber);
            return;
        }
    }
    if (unsupported_.size() < limits_.maxWarnings) {
        unsupported_.emplace_back(name, Note{});
        unsupported_.back().second.Add(lineNumber);
    } else {
        ++otherUnsupportedKeywords_;
    }
}

Result<ObjModel> Parser::Run() {
    if (text_.size() >= 2) {
        const auto first = static_cast<unsigned char>(text_[0]);
        const auto second = static_cast<unsigned char>(text_[1]);
        if ((first == 0xFF && second == 0xFE) || (first == 0xFE && second == 0xFF)) {
            return MakeError(ErrorCode::Unsupported, "OBJ file is encoded as UTF-16; only UTF-8 (or ASCII) text is supported.");
        }
    }
    const std::size_t nul = textscan::FindNul(text_);
    if (nul != std::string_view::npos) {
        return MakeError(ErrorCode::CorruptData, "OBJ file contains a NUL byte at offset " + std::to_string(nul)
            + ": it is binary or UTF-16 data, not a text OBJ.");
    }

    const std::size_t tokenCap = std::max(kMinTokenCap, std::min(limits_.maxFaceCorners, kMaxTokenCap) + 2);
    textscan::LineReader reader(text_);
    std::string_view line;
    std::size_t lineNumber = 0;
    while (reader.Next(line, lineNumber)) {
        const bool complete = textscan::Tokenize(line, tokens_, tokenCap);
        if (tokens_.empty()) {
            continue;
        }
        if (!complete && IsReadKeyword(tokens_[0])) {
            return Fail(lineNumber, "a '" + std::string(tokens_[0]) + "' statement has more than "
                + std::to_string(tokenCap) + " tokens.", ErrorCode::ResourceLimit);
        }
        if (auto handled = Dispatch(lineNumber); !handled) {
            return handled.GetError();
        }
    }
    stats_.lines = reader.PhysicalLines();
    return Finish();
}

Result<void> Parser::Dispatch(std::size_t lineNumber) {
    const std::string_view keyword = tokens_[0];
    if (keyword == "v") {
        return ParsePosition(lineNumber);
    }
    if (keyword == "vt") {
        return ParseTexCoord(lineNumber);
    }
    if (keyword == "vn") {
        return ParseNormal(lineNumber);
    }
    if (keyword == "f") {
        return ParseFace(lineNumber);
    }
    if (keyword == "o" || keyword == "g") {
        currentName_ = Join(tokens_, 1);
        currentPart_.reset();
        return {};
    }
    if (keyword == "usemtl") {
        currentMaterial_ = Join(tokens_, 1);
        currentPart_.reset();
        return {};
    }
    if (keyword == "mtllib") {
        for (std::size_t i = 1; i < tokens_.size(); ++i) {
            const std::string name(tokens_[i]);
            if (std::find(materialLibraries_.begin(), materialLibraries_.end(), name) != materialLibraries_.end()) {
                continue;
            }
            if (materialLibraries_.size() >= kMaxMaterialLibraries) {
                skippedLibraries_.Add(lineNumber);
                continue;
            }
            materialLibraries_.push_back(name);
        }
        return {};
    }
    if (keyword == "s") {
        // Accepted, but smoothing groups are not honored (see ObjParser.h). Only the generated
        // normals care: they are flat, so a note is made when one is generated inside a group.
        smoothingActive_ = tokens_.size() > 1 && tokens_[1] != "off" && tokens_[1] != "0";
        return {};
    }
    NoteUnsupported(keyword, lineNumber);
    return {};
}

Result<void> Parser::ParsePosition(std::size_t lineNumber) {
    const std::size_t operands = tokens_.size() - 1;
    if (operands != 3 && operands != 4 && operands != 6) {
        return Fail(lineNumber, "a position ('v') needs 3 numbers (x y z), optionally followed by w or by r g b; got "
            + std::to_string(operands) + ".");
    }
    if (positions_.size() >= limits_.maxPositions) {
        return Fail(lineNumber, "the file defines more than " + std::to_string(limits_.maxPositions) + " positions.",
            ErrorCode::ResourceLimit);
    }
    std::array<float, 6> values{};
    for (std::size_t i = 0; i < operands; ++i) {
        if (!ParseFloat(tokens_[i + 1], values[i])) {
            return Fail(lineNumber, Quote(tokens_[i + 1]) + " is not a finite number.");
        }
    }
    positions_.push_back({values[0], values[1], values[2]});
    ++stats_.positions;
    if (operands == 4 && values[3] != 1.0f) {
        weightedPositions_.Add(lineNumber);
    }
    if (importColors_) {
        std::array<float, 3> color{1.0f, 1.0f, 1.0f};
        if (operands == 6) {
            for (std::size_t i = 0; i < 3; ++i) color[i] = std::clamp(values[3 + i], 0.0f, 1.0f);
        }
        positionColors_.push_back(color);
    } else if (operands == 6) {
        coloredPositions_.Add(lineNumber);
    }
    return {};
}

Result<void> Parser::ParseTexCoord(std::size_t lineNumber) {
    const std::size_t operands = tokens_.size() - 1;
    if (operands < 1 || operands > 3) {
        return Fail(lineNumber, "a texture coordinate ('vt') needs 1 to 3 numbers (u [v [w]]); got "
            + std::to_string(operands) + ".");
    }
    if (texCoords_.size() >= limits_.maxPositions) {
        return Fail(lineNumber, "the file defines more than " + std::to_string(limits_.maxPositions)
            + " texture coordinates.", ErrorCode::ResourceLimit);
    }
    std::array<float, 3> values{};
    for (std::size_t i = 0; i < operands; ++i) {
        if (!ParseFloat(tokens_[i + 1], values[i])) {
            return Fail(lineNumber, Quote(tokens_[i + 1]) + " is not a finite number.");
        }
    }
    texCoords_.push_back({values[0], values[1]});
    ++stats_.texCoords;
    return {};
}

Result<void> Parser::ParseNormal(std::size_t lineNumber) {
    const std::size_t operands = tokens_.size() - 1;
    if (operands != 3) {
        return Fail(lineNumber, "a normal ('vn') needs 3 numbers (x y z); got " + std::to_string(operands) + ".");
    }
    if (normals_.size() >= limits_.maxPositions) {
        return Fail(lineNumber, "the file defines more than " + std::to_string(limits_.maxPositions) + " normals.",
            ErrorCode::ResourceLimit);
    }
    std::array<float, 3> values{};
    for (std::size_t i = 0; i < 3; ++i) {
        if (!ParseFloat(tokens_[i + 1], values[i])) {
            return Fail(lineNumber, Quote(tokens_[i + 1]) + " is not a finite number.");
        }
    }
    NormalEntry entry;
    const double x = values[0];
    const double y = values[1];
    const double z = values[2];
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length > 0.0 && std::isfinite(length)) {
        // Converted to the engine's handedness: Z is negated (see ObjParser.h).
        entry.value = {static_cast<float>(x / length), static_cast<float>(y / length), static_cast<float>(-z / length)};
        entry.usable = true;
    }
    normals_.push_back(entry);
    ++stats_.normals;
    return {};
}

Result<void> Parser::ParseFace(std::size_t lineNumber) {
    const std::size_t cornerCount = tokens_.size() - 1;
    if (cornerCount < 3) {
        return Fail(lineNumber, "a face ('f') needs at least 3 corners; got " + std::to_string(cornerCount) + ".");
    }
    if (cornerCount > limits_.maxFaceCorners) {
        return Fail(lineNumber, "a face with " + std::to_string(cornerCount) + " corners exceeds the limit of "
            + std::to_string(limits_.maxFaceCorners) + ".", ErrorCode::ResourceLimit);
    }
    corners_.clear();
    for (std::size_t i = 1; i <= cornerCount; ++i) {
        const std::string_view token = tokens_[i];
        CornerReference reference;
        if (!ParseCornerToken(token, reference)) {
            return Fail(lineNumber, "malformed face corner " + Quote(token)
                + " (expected v, v/vt, v//vn or v/vt/vn with integer indices).");
        }
        Corner corner;
        const auto position = ResolveIndex(reference.position, positions_.size());
        if (!position) {
            return Fail(lineNumber, reference.position == 0
                ? "position index 0 in " + Quote(token) + " is invalid: OBJ indices start at 1."
                : "position index " + std::to_string(reference.position) + " in " + Quote(token)
                    + " is out of range: " + Count(positions_.size(), "position is", "positions are")
                    + " defined at this point (negative indices count back from the last one).");
        }
        const auto& source = positions_[*position];
        corner.position = {source[0], source[1], -source[2]}; // handedness: negate Z
        if (importColors_) {
            corner.color = positionColors_[*position];
        }
        if (reference.hasUv) {
            const auto uv = ResolveIndex(reference.uv, texCoords_.size());
            if (!uv) {
                return Fail(lineNumber, reference.uv == 0
                    ? "texture coordinate index 0 in " + Quote(token) + " is invalid: OBJ indices start at 1."
                    : "texture coordinate index " + std::to_string(reference.uv) + " in " + Quote(token)
                        + " is out of range: " + Count(texCoords_.size(), "texture coordinate is", "texture coordinates are")
                        + " defined at this point.");
            }
            corner.hasUv = true;
            corner.uv = {texCoords_[*uv][0], static_cast<float>(1.0 - static_cast<double>(texCoords_[*uv][1]))};
        }
        if (reference.hasNormal) {
            const auto normal = ResolveIndex(reference.normal, normals_.size());
            if (!normal) {
                return Fail(lineNumber, reference.normal == 0
                    ? "normal index 0 in " + Quote(token) + " is invalid: OBJ indices start at 1."
                    : "normal index " + std::to_string(reference.normal) + " in " + Quote(token)
                        + " is out of range: " + Count(normals_.size(), "normal is", "normals are")
                        + " defined at this point.");
            }
            if (normals_[*normal].usable) {
                corner.hasNormal = true;
                corner.normal = normals_[*normal].value;
            } else {
                zeroLengthNormals_.Add(lineNumber);
            }
        }
        corners_.push_back(corner);
    }
    ++stats_.faces;
    return EmitFace(lineNumber);
}

Result<PartBuilder*> Parser::CurrentPart(std::size_t lineNumber) {
    if (currentPart_) {
        return &parts_[*currentPart_];
    }
    const auto key = std::make_pair(currentName_, currentMaterial_);
    const auto found = partIndex_.find(key);
    if (found != partIndex_.end()) {
        currentPart_ = found->second;
        return &parts_[*currentPart_];
    }
    if (parts_.size() >= limits_.maxParts) {
        return Fail(lineNumber, "the file defines more than " + std::to_string(limits_.maxParts)
            + " parts (object/group and material combinations).", ErrorCode::ResourceLimit);
    }
    PartBuilder builder;
    builder.part.name = currentName_;
    builder.part.materialName = currentMaterial_;
    parts_.push_back(std::move(builder));
    currentPart_ = parts_.size() - 1;
    partIndex_.emplace(key, *currentPart_);
    return &parts_[*currentPart_];
}

Result<void> Parser::EmitFace(std::size_t lineNumber) {
    auto current = CurrentPart(lineNumber);
    if (!current) {
        return current.GetError();
    }
    PartBuilder& part = *current.Value();
    if (corners_.size() > 3 && !IsConvexAndPlanar(corners_)) {
        nonConvexPolygons_.Add(lineNumber);
    }
    // Fan from the first corner. The order is reversed (0, i + 1, i) for the handedness change.
    for (std::size_t i = 1; i + 1 < corners_.size(); ++i) {
        if (auto emitted = EmitTriangle(part, lineNumber, corners_[0], corners_[i + 1], corners_[i]); !emitted) {
            return emitted;
        }
    }
    return {};
}

Result<void> Parser::EmitTriangle(PartBuilder& part, std::size_t lineNumber,
        const Corner& a, const Corner& b, const Corner& c) {
    const Vec3d pa = ToVec(a.position);
    const Vec3d edge1 = ToVec(b.position) - pa;
    const Vec3d edge2 = ToVec(c.position) - pa;
    const Vec3d cross = Cross(edge1, edge2);
    const double crossLength = Length(cross);
    const double edgeProduct = Length(edge1) * Length(edge2);
    // A triangle whose corners are (nearly) collinear or coincident has no area and no normal:
    // |cross| / (|edge1| |edge2|) is the sine of the angle between its first two edges, and below
    // kMinEdgeAngleSine (a hair-thin needle) the flat normal would only be rounding noise. The
    // comparison is also false for zero, so exactly collinear and coincident corners are caught
    // too. Every operand is a double built from finite floats, so nothing here can overflow.
    if (!(crossLength > kMinEdgeAngleSine * edgeProduct)) {
        ++stats_.degenerateTriangles;
        degenerateTriangles_.Add(lineNumber);
        return {};
    }
    if (stats_.triangles >= limits_.maxTriangles) {
        return Fail(lineNumber, "the file produces more than " + std::to_string(limits_.maxTriangles) + " triangles.",
            ErrorCode::ResourceLimit);
    }
    const std::array<float, 3> flat{static_cast<float>(cross.x / crossLength),
        static_cast<float>(cross.y / crossLength), static_cast<float>(cross.z / crossLength)};

    for (const Corner* corner : {&a, &b, &c}) {
        std::array<float, 3> normal = flat;
        if (corner->hasNormal) {
            normal = corner->normal;
        } else {
            ++stats_.generatedNormals;
            generatedNormals_.Add(lineNumber);
            if (smoothingActive_) {
                flatInSmoothingGroup_.Add(lineNumber);
            }
        }
        std::array<float, 2> uv{0.0f, 0.0f};
        if (corner->hasUv) {
            uv = corner->uv;
        } else {
            ++stats_.defaultedTexCoords;
            defaultedTexCoords_.Add(lineNumber);
        }
        std::array<float, 3> position = corner->position;
        for (float& component : position) {
            component = NoNegativeZero(component);
        }
        for (float& component : normal) {
            component = NoNegativeZero(component);
        }
        for (float& component : uv) {
            component = NoNegativeZero(component);
        }
        const VertexKey key{Bits(position[0]), Bits(position[1]), Bits(position[2]),
            Bits(uv[0]), Bits(uv[1]), Bits(normal[0]), Bits(normal[1]), Bits(normal[2]),
            Bits(corner->color[0]), Bits(corner->color[1]), Bits(corner->color[2])};
        const auto found = part.lookup.find(key);
        if (found != part.lookup.end()) {
            part.part.mesh.indices.push_back(found->second);
            continue;
        }
        if (part.part.mesh.vertices.size() >= limits_.maxVerticesPerPart) {
            return Fail(lineNumber, "part '" + part.part.name + "' needs more than "
                + std::to_string(limits_.maxVerticesPerPart) + " vertices.", ErrorCode::ResourceLimit);
        }
        const auto index = static_cast<std::uint32_t>(part.part.mesh.vertices.size());
        part.part.mesh.vertices.emplace_back(position,
            std::array<float, 4>{corner->color[0], corner->color[1], corner->color[2], 1.0f}, uv, normal);
        part.lookup.emplace(key, index);
        part.part.mesh.indices.push_back(index);
    }
    ++stats_.triangles;
    return {};
}

Result<ObjModel> Parser::Finish() {
    ObjModel model;
    for (PartBuilder& builder : parts_) {
        if (builder.part.mesh.indices.empty()) {
            ++droppedParts_;
            continue;
        }
        builder.lookup = {};
        model.parts.push_back(std::move(builder.part));
    }
    if (model.parts.empty()) {
        std::string reason = "OBJ file contains no renderable triangle (" + Count(stats_.positions, "position", "positions")
            + ", " + Count(stats_.faces, "face", "faces") + " read";
        if (stats_.degenerateTriangles > 0) {
            reason += ", " + Count(stats_.degenerateTriangles, "degenerate triangle", "degenerate triangles") + " removed";
        }
        reason += ").";
        return MakeError(ErrorCode::CorruptData, reason);
    }

    for (const auto& [keyword, note] : unsupported_) {
        AddWarning("Unsupported statement '" + keyword + "' was ignored (" + Count(note.count, "time", "times")
            + ", first at line " + std::to_string(note.firstLine) + ").");
    }
    if (otherUnsupportedKeywords_ > 0) {
        AddWarning(Count(otherUnsupportedKeywords_, "further unsupported statement", "further unsupported statements")
            + " ignored.");
    }
    if (coloredPositions_.count > 0) {
        AddWarning("Vertex colors on " + Count(coloredPositions_.count, "position", "positions")
            + " were ignored (first at line " + std::to_string(coloredPositions_.firstLine) + ").");
    }
    if (weightedPositions_.count > 0) {
        AddWarning("The w component of " + Count(weightedPositions_.count, "position", "positions")
            + " is ignored (first at line " + std::to_string(weightedPositions_.firstLine) + ").");
    }
    if (zeroLengthNormals_.count > 0) {
        AddWarning(Count(zeroLengthNormals_.count, "face corner refers", "face corners refer")
            + " to a zero-length normal, which counts as no normal (first at line "
            + std::to_string(zeroLengthNormals_.firstLine) + ").");
    }
    if (generatedNormals_.count > 0) {
        AddWarning("Flat normals were generated for " + Count(generatedNormals_.count, "face corner", "face corners")
            + " without a normal (first at line " + std::to_string(generatedNormals_.firstLine) + ").");
    }
    if (flatInSmoothingGroup_.count > 0) {
        AddWarning(Count(flatInSmoothingGroup_.count, "face corner", "face corners")
            + " without a normal lie in a smoothing group ('s'), which is not supported: they are shaded flat (first at line "
            + std::to_string(flatInSmoothingGroup_.firstLine) + ").");
    }
    if (defaultedTexCoords_.count > 0) {
        AddWarning(Count(defaultedTexCoords_.count, "face corner", "face corners")
            + " without texture coordinates received (0, 0) (first at line "
            + std::to_string(defaultedTexCoords_.firstLine) + ").");
    }
    if (nonConvexPolygons_.count > 0) {
        AddWarning(Count(nonConvexPolygons_.count, "polygon is", "polygons are")
            + " concave or not planar; the triangle fan may be wrong for them (first at line "
            + std::to_string(nonConvexPolygons_.firstLine) + ").");
    }
    if (degenerateTriangles_.count > 0) {
        AddWarning(Count(degenerateTriangles_.count, "degenerate triangle", "degenerate triangles")
            + " without area " + (degenerateTriangles_.count == 1 ? "was" : "were") + " removed (first at line "
            + std::to_string(degenerateTriangles_.firstLine) + ").");
    }
    if (droppedParts_ > 0) {
        AddWarning(Count(droppedParts_, "part", "parts") + " without any usable triangle "
            + (droppedParts_ == 1 ? "was" : "were") + " dropped.");
    }
    if (skippedLibraries_.count > 0) {
        AddWarning("More than " + std::to_string(kMaxMaterialLibraries) + " material libraries are declared; the extra ones are ignored (first at line "
            + std::to_string(skippedLibraries_.firstLine) + ").");
    }
    if (suppressedWarnings_ > 0) {
        warnings_.push_back(Count(suppressedWarnings_, "further warning was", "further warnings were") + " suppressed.");
    }

    model.materialLibraries = std::move(materialLibraries_);
    model.warnings = std::move(warnings_);
    model.stats = stats_;
    return model;
}

} // namespace

Result<ObjModel> ParseObj(std::string_view text, const ObjOptions& options) {
    return Parser(text, options).Run();
}

} // namespace hollow
