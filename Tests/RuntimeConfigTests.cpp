#include "Engine/Core/RuntimeConfig.h"
#include "TestSupport.h"
using namespace hollow; using namespace hollow::test;
HOLLOW_TEST(RuntimeConfigParsesDefaultsAndRejectsInvalidValues) {
    const RuntimeConfig config = RequireValue(RuntimeConfigParser::Parse("width=800 height=600 vsync=0 clear_r=0.2 clear_g=0.3 clear_b=0.4 clear_a=1"));
    RequireEqual(config.width, 800, "width"); RequireEqual(config.height, 600, "height"); Require(!config.vsync, "vsync");
    RequireNear(config.clearColor[2], 0.4, 1e-6, "clear color");
    RequireError(RuntimeConfigParser::Parse("width=0"), ErrorCode::OutOfRange, "dimensions");
    RequireError(RuntimeConfigParser::Parse("unknown=1"), ErrorCode::Unsupported, "Unknown");
}
int main(int argc, char** argv) { return RunAll("HollowRuntimeConfigTests", argc, argv); }
