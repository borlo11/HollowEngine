#include "Engine/Core/RuntimeConfig.h"
#include <cmath>
#include <sstream>
namespace hollow {
Result<RuntimeConfig> RuntimeConfigParser::Parse(std::string_view text) {
    RuntimeConfig result; std::istringstream in{std::string(text)}; std::string token;
    while (in >> token) {
        const std::size_t equals = token.find('=');
        if (equals == std::string::npos || equals == 0 || equals + 1 == token.size())
            return MakeError(ErrorCode::CorruptData, "Expected key=value.");
        const std::string key = token.substr(0, equals);
        const std::string value = token.substr(equals + 1);
        std::istringstream parsed(value);
        if (key == "width") parsed >> result.width; else if (key == "height") parsed >> result.height;
        else if (key == "vsync") { int v; parsed >> v; result.vsync = v != 0; }
        else if (key == "clear_r") parsed >> result.clearColor[0];
        else if (key == "clear_g") parsed >> result.clearColor[1];
        else if (key == "clear_b") parsed >> result.clearColor[2];
        else if (key == "clear_a") parsed >> result.clearColor[3];
        else return MakeError(ErrorCode::Unsupported, "Unknown runtime setting: " + key);
        if (parsed.fail()) return MakeError(ErrorCode::CorruptData, "Invalid value for runtime setting: " + key);
    }
    if (result.width <= 0 || result.height <= 0 || result.width > 16384 || result.height > 16384)
        return MakeError(ErrorCode::OutOfRange, "Runtime dimensions are outside the supported range.");
    for (const float component : result.clearColor) {
        if (!std::isfinite(component) || component < 0.0f || component > 1.0f)
            return MakeError(ErrorCode::InvalidArgument, "Clear color components must be finite in [0, 1].");
    }
    return result;
}
}
