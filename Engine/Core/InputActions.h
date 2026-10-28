#pragma once
#include "Engine/Core/Input.h"
#include <SDL3/SDL_scancode.h>
#include <array>
namespace hollow {
struct InputActionMap {
    std::array<SDL_Scancode, 16> bindings{};
    std::array<bool, 16> previous{};
    std::array<bool, 16> current{};
    void Update(const Input& input) noexcept { previous = current; for (std::size_t i=0;i<bindings.size();++i) current[i] = input.IsKeyDown(bindings[i]); }
    [[nodiscard]] bool Held(std::size_t action) const noexcept { return action < current.size() && current[action]; }
    [[nodiscard]] bool Pressed(std::size_t action) const noexcept { return action < current.size() && current[action] && !previous[action]; }
    [[nodiscard]] bool Released(std::size_t action) const noexcept { return action < current.size() && !current[action] && previous[action]; }
};
}
