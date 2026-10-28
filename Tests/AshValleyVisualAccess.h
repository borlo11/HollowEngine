#pragma once

#include "Game/AshValleyGame.h"

namespace hollow::game {

// Offline visual QA only. Overrides the viewing camera without teleporting the player,
// changing progress, writing saves or adding flight controls to the shipped game.
struct AshValleyVisualAccess {
    static auto LoadForestPreview(AshValleyGame& game) { return game.LoadForestPilotLibrary(); }
    static DirectX::XMFLOAT3 EnvironmentCenter(const AshValleyGame& game,std::size_t index) {
        return game.environment_.at(index).center;
    }
    static void ResetLodHistory(AshValleyGame& game) {
        for(auto& instance:game.environment_)instance.previousLevel=3;
    }
    static void SetView(AshValleyGame& game, DirectX::XMFLOAT3 eye, float yaw, float pitch) {
        game.camera_ = Camera(eye, yaw, pitch);
        DirectX::XMStoreFloat4x4(&game.frame_.view, game.camera_.View());
    }
    static void SetTime(AshValleyGame& game, float seconds) {
        game.visualTime_ = seconds;
        game.lighting_.timeSeconds = seconds;
    }
};

} // namespace hollow::game
