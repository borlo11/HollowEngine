#include "Engine/Assets/MtlParser.h"

#include "Engine/Assets/TextScan.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_set>
#include <utility>

namespace hollow {
namespace {

using textscan::ParseFloat;

constexpr std::size_t kMaxKeywordLength = 32;
// Same bound as in the OBJ parser: a statement is split into at most this many tokens.
constexpr std::size_t kMaxTokensPerStatement = 4096;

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

[[nodiscard]] std::string Count(std::size_t count, const char* singular, const char* plural) {
    return std::to_string(count) + " " + (count == 1 ? singular : plural);
}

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

// How many operands a map option takes: {minimum, maximum}, or nullopt for an unknown option.
// The offset/scale/turbulence options take one to three *numbers*, so they are measured by what
// follows them rather than by a fixed count.
[[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> OptionArity(std::string_view option) noexcept {
    if (option == "-blendu" || option == "-blendv" || option == "-cc" || option == "-clamp"
            || option == "-imfchan" || option == "-texres" || option == "-bm") {
        return std::make_pair<std::size_t, std::size_t>(1, 1);
    }
    if (option == "-mm") {
        return std::make_pair<std::size_t, std::size_t>(2, 2);
    }
    if (option == "-o" || option == "-s" || option == "-t") {
        return std::make_pair<std::size_t, std::size_t>(1, 3);
    }
    return std::nullopt;
}

class Parser final {
public:
    Parser(std::string_view text, const MtlLimits& limits) : text_(text), limits_(limits) {}

    [[nodiscard]] Result<MtlLibrary> Run();

private:
    void Dispatch(std::size_t lineNumber, std::string_view line);
    void ParseDiffuse(std::size_t lineNumber);
    void ParseDiffuseMap(std::size_t lineNumber, std::string_view line);
    [[nodiscard]] Result<void> StartMaterial(std::size_t lineNumber);
    void AddWarning(std::string message);
    void NoteUnsupported(std::string_view keyword, std::size_t lineNumber);

    std::string_view text_;
    MtlLimits limits_;
    std::vector<std::string_view> tokens_;

    MtlLibrary library_;
    std::unordered_set<std::string> names_;
    // The material receiving property statements; null while skipping a duplicate/unnamed one.
    MtlMaterial* current_ = nullptr;
    bool inSkippedMaterial_ = false;
    std::size_t suppressedWarnings_ = 0;

    std::vector<std::pair<std::string, Note>> unsupported_;
    std::size_t otherUnsupported_ = 0;
    Note clampedColors_;
    Note mapOptions_;
};

void Parser::AddWarning(std::string message) {
    if (library_.warnings.size() < limits_.maxWarnings) {
        library_.warnings.push_back(std::move(message));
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
        ++otherUnsupported_;
    }
}

Result<MtlLibrary> Parser::Run() {
    if (text_.size() >= 2) {
        const auto first = static_cast<unsigned char>(text_[0]);
        const auto second = static_cast<unsigned char>(text_[1]);
        if ((first == 0xFF && second == 0xFE) || (first == 0xFE && second == 0xFF)) {
            return MakeError(ErrorCode::Unsupported, "MTL file is encoded as UTF-16; only UTF-8 (or ASCII) text is supported.");
        }
    }
    const std::size_t nul = textscan::FindNul(text_);
    if (nul != std::string_view::npos) {
        return MakeError(ErrorCode::CorruptData, "MTL file contains a NUL byte at offset " + std::to_string(nul)
            + ": it is binary or UTF-16 data, not a text MTL.");
    }

    textscan::LineReader reader(text_);
    std::string_view line;
    std::size_t lineNumber = 0;
    while (reader.Next(line, lineNumber)) {
        const bool complete = textscan::Tokenize(line, tokens_, kMaxTokensPerStatement);
        if (tokens_.empty()) {
            continue;
        }
        if (!complete && (tokens_[0] == "newmtl" || tokens_[0] == "Kd" || tokens_[0] == "map_Kd")) {
            // Stop the current material from taking the following statements as belonging to a
            // line that was never understood.
            AddWarning("Line " + std::to_string(lineNumber) + ": a '" + std::string(tokens_[0]) + "' statement with more than "
                + std::to_string(kMaxTokensPerStatement) + " tokens is ignored.");
            if (tokens_[0] == "newmtl") {
                current_ = nullptr;
                inSkippedMaterial_ = true;
            }
            continue;
        }
        if (tokens_[0] == "newmtl") {
            if (auto started = StartMaterial(lineNumber); !started) {
                return started.GetError();
            }
            continue;
        }
        Dispatch(lineNumber, line);
    }

    for (const auto& [keyword, note] : unsupported_) {
        AddWarning("Unsupported material property '" + keyword + "' was ignored (" + Count(note.count, "time", "times")
            + ", first at line " + std::to_string(note.firstLine) + ").");
    }
    if (otherUnsupported_ > 0) {
        AddWarning(Count(otherUnsupported_, "further unsupported property", "further unsupported properties") + " ignored.");
    }
    if (clampedColors_.count > 0) {
        AddWarning(Count(clampedColors_.count, "diffuse color has", "diffuse colors have")
            + " components above 1, which were clamped to 1 (first at line "
            + std::to_string(clampedColors_.firstLine) + ").");
    }
    if (mapOptions_.count > 0) {
        AddWarning("The options of " + Count(mapOptions_.count, "map_Kd statement", "map_Kd statements")
            + " (scale, offset, clamp, ...) are ignored (first at line " + std::to_string(mapOptions_.firstLine) + ").");
    }
    if (suppressedWarnings_ > 0) {
        library_.warnings.push_back(Count(suppressedWarnings_, "further warning was", "further warnings were") + " suppressed.");
    }
    return std::move(library_);
}

Result<void> Parser::StartMaterial(std::size_t lineNumber) {
    current_ = nullptr;
    inSkippedMaterial_ = true;
    std::string name;
    for (std::size_t i = 1; i < tokens_.size(); ++i) {
        if (i > 1) {
            name.push_back(' ');
        }
        name.append(tokens_[i]);
    }
    if (name.empty()) {
        AddWarning("Line " + std::to_string(lineNumber) + ": 'newmtl' without a name; its properties are ignored.");
        return {};
    }
    if (!names_.insert(name).second) {
        AddWarning("Line " + std::to_string(lineNumber) + ": material " + Quote(name)
            + " is defined again; the first definition is kept and this one is ignored.");
        return {};
    }
    if (library_.materials.size() >= limits_.maxMaterials) {
        return MakeError(ErrorCode::ResourceLimit, "MTL line " + std::to_string(lineNumber) + ": the library defines more than "
            + std::to_string(limits_.maxMaterials) + " materials.");
    }
    library_.materials.push_back(MtlMaterial{});
    library_.materials.back().name = std::move(name);
    current_ = &library_.materials.back();
    inSkippedMaterial_ = false;
    return {};
}

void Parser::Dispatch(std::size_t lineNumber, std::string_view line) {
    const std::string_view keyword = tokens_[0];
    const bool known = keyword == "Kd" || keyword == "map_Kd";
    if (!known) {
        NoteUnsupported(keyword, lineNumber);
        return;
    }
    if (current_ == nullptr) {
        if (!inSkippedMaterial_) {
            AddWarning("Line " + std::to_string(lineNumber) + ": '" + std::string(keyword)
                + "' appears before any 'newmtl' and is ignored.");
        }
        return;
    }
    if (keyword == "Kd") {
        ParseDiffuse(lineNumber);
    } else {
        ParseDiffuseMap(lineNumber, line);
    }
}

void Parser::ParseDiffuse(std::size_t lineNumber) {
    const std::size_t operands = tokens_.size() - 1;
    if (operands >= 1 && (tokens_[1] == "spectral" || tokens_[1] == "xyz")) {
        AddWarning("Line " + std::to_string(lineNumber) + ": 'Kd " + std::string(tokens_[1])
            + "' is not supported; the diffuse color of material " + Quote(current_->name) + " is unchanged.");
        return;
    }
    if (operands != 1 && operands != 3) {
        AddWarning("Line " + std::to_string(lineNumber) + ": 'Kd' needs 1 or 3 numbers (got " + std::to_string(operands)
            + "); the diffuse color of material " + Quote(current_->name) + " is unchanged.");
        return;
    }
    std::array<float, 3> color{};
    for (std::size_t i = 0; i < operands; ++i) {
        if (!ParseFloat(tokens_[i + 1], color[i])) {
            AddWarning("Line " + std::to_string(lineNumber) + ": " + Quote(tokens_[i + 1])
                + " is not a finite number; the diffuse color of material " + Quote(current_->name) + " is unchanged.");
            return;
        }
        if (color[i] < 0.0f) {
            AddWarning("Line " + std::to_string(lineNumber) + ": negative diffuse component " + Quote(tokens_[i + 1])
                + "; the diffuse color of material " + Quote(current_->name) + " is unchanged.");
            return;
        }
    }
    if (operands == 1) {
        color[1] = color[0];
        color[2] = color[0];
    }
    bool clamped = false;
    for (float& component : color) {
        if (component > 1.0f) {
            component = 1.0f;
            clamped = true;
        }
    }
    if (clamped) {
        clampedColors_.Add(lineNumber);
    }
    current_->diffuse = color;
}

void Parser::ParseDiffuseMap(std::size_t lineNumber, std::string_view line) {
    std::size_t index = 1;
    bool hadOptions = false;
    while (index < tokens_.size() && tokens_[index].size() > 1 && tokens_[index].front() == '-') {
        const auto arity = OptionArity(tokens_[index]);
        if (!arity) {
            AddWarning("Line " + std::to_string(lineNumber) + ": unknown map option " + Quote(tokens_[index])
                + "; the texture of material " + Quote(current_->name) + " is ignored.");
            return;
        }
        hadOptions = true;
        ++index;
        // Consume the operands: exactly `first` for fixed-size options, and for the variable
        // ones up to `second` tokens that look like numbers (the file name never does here).
        std::size_t consumed = 0;
        float ignored = 0.0f;
        while (index < tokens_.size() && consumed < arity->second) {
            const bool fixed = arity->first == arity->second;
            if (!fixed && consumed >= arity->first && !ParseFloat(tokens_[index], ignored)) {
                break;
            }
            ++consumed;
            ++index;
        }
        if (consumed < arity->first) {
            AddWarning("Line " + std::to_string(lineNumber) + ": the map option is missing its value; the texture of material "
                + Quote(current_->name) + " is ignored.");
            return;
        }
    }
    if (index >= tokens_.size()) {
        AddWarning("Line " + std::to_string(lineNumber) + ": 'map_Kd' without a file name; the texture of material "
            + Quote(current_->name) + " is ignored.");
        return;
    }
    // The file name is the rest of the line, so names with spaces survive.
    const char* const begin = tokens_[index].data();
    const char* const end = line.data() + line.size();
    current_->diffuseTexture = std::string(textscan::TrimBlanks(std::string_view(begin, static_cast<std::size_t>(end - begin))));
    if (hadOptions) {
        mapOptions_.Add(lineNumber);
    }
}

} // namespace

Result<MtlLibrary> ParseMtl(std::string_view text, const MtlLimits& limits) {
    return Parser(text, limits).Run();
}

} // namespace hollow
