#pragma once

#include "Game/AshValleyGame.h"

#include <filesystem>
#include <iosfwd>
#include <span>
#include <string>

namespace hollow::test {
struct GpuBenchmarkOptions {
    std::filesystem::path output;
    int frames=240,warmup=40,capHz=0;
    bool vsync=false,empty=false;
    std::string mode="presented",quality="all",view="all";
};
struct GpuBenchmarkView {const char* name;DirectX::XMFLOAT3 eye;float yaw,pitch;};
void RunGpuBenchmark(game::AshValleyGame& game,Application& application,const RuntimeConfig& config,
    const GpuBenchmarkOptions& options,std::span<const GpuBenchmarkView> views,std::ostream& log);
} // namespace hollow::test
