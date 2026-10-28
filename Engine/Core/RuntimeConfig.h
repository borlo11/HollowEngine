#pragma once
#include "Engine/Core/Result.h"
#include <array>
#include <string>
#include <string_view>
namespace hollow {
struct RuntimeConfig { int width = 1280; int height = 720; bool vsync = true; std::array<float,4> clearColor{0.1f,0.18f,0.16f,1.0f}; };
class RuntimeConfigParser final { public: static Result<RuntimeConfig> Parse(std::string_view text); };
}
