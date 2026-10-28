add_executable(HollowRuntimeSmoke RuntimeSmoke.cpp)
target_link_libraries(HollowRuntimeSmoke PRIVATE Hollow::Engine)
if(MSVC)
    target_compile_options(HollowRuntimeSmoke PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowRuntimeSmoke PROPERTIES FOLDER Tests)
add_test(NAME Hollow.RuntimeSmoke COMMAND HollowRuntimeSmoke)
set_tests_properties(Hollow.RuntimeSmoke PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)

add_executable(HollowRendererSmoke RendererSmoke.cpp)
target_link_libraries(HollowRendererSmoke PRIVATE Hollow::Engine)
if(MSVC)
    target_compile_options(HollowRendererSmoke PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowRendererSmoke PROPERTIES FOLDER Tests)
add_test(NAME Hollow.RendererSmoke COMMAND HollowRendererSmoke)
set_tests_properties(Hollow.RendererSmoke PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)

add_executable(HollowCameraInputSmoke CameraInputSmoke.cpp)
target_link_libraries(HollowCameraInputSmoke PRIVATE Hollow::Engine)
if(MSVC)
    target_compile_options(HollowCameraInputSmoke PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowCameraInputSmoke PROPERTIES FOLDER Tests)
add_test(NAME Hollow.CameraInputSmoke COMMAND HollowCameraInputSmoke)
set_tests_properties(Hollow.CameraInputSmoke PROPERTIES TIMEOUT 15 RUN_SERIAL TRUE)

# Test-only files (deliberately malformed models, ...) are copied next to the executables like
# Assets/, but into their own folder so that they never ship with the game.
add_custom_target(HollowTestFixtures ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/Fixtures" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Fixtures"
    COMMENT "Copying test fixtures to the runtime directory"
    VERBATIM
)
set_target_properties(HollowTestFixtures PROPERTIES FOLDER Tests)

# ---------------------------------------------------------------------------------------------
# Tests added from 0.08 on. hollow_add_test builds one executable, registers one CTest test and
# makes sure the Assets/ folder has been copied next to the executable before it runs.
#   SERIAL   - run alone (anything that creates a window/GPU device or changes process state)
# CPU-only suites link Hollow::Core and need no GPU, window or SDL.
# ---------------------------------------------------------------------------------------------
function(hollow_add_test target)
    cmake_parse_arguments(ARG "SERIAL" "NAME;TIMEOUT" "SOURCES;LIBRARIES;DEFINITIONS" ${ARGN})
    add_executable(${target} ${ARG_SOURCES})
    target_link_libraries(${target} PRIVATE ${ARG_LIBRARIES})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/generated")
    if(ARG_DEFINITIONS)
        target_compile_definitions(${target} PRIVATE ${ARG_DEFINITIONS})
    endif()
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_dependencies(${target} HollowAssets HollowTestFixtures)
    set_target_properties(${target} PROPERTIES FOLDER Tests)
    add_test(NAME ${ARG_NAME} COMMAND ${target})
    set_tests_properties(${ARG_NAME} PROPERTIES TIMEOUT ${ARG_TIMEOUT})
    if(ARG_SERIAL)
        set_tests_properties(${ARG_NAME} PROPERTIES RUN_SERIAL TRUE)
    endif()
endfunction()

# Absolute source directory for tests that cross-check the HLSL sources (a generated header rather
# than a compile definition, so paths containing spaces need no quoting tricks).
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/TestPaths.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/TestPaths.h" @ONLY)

hollow_add_test(HollowAssetTests
    NAME Hollow.AssetTests TIMEOUT 30
    SOURCES AssetTests.cpp TestSupport.h TestFiles.h
    LIBRARIES Hollow::Core
    DEFINITIONS HOLLOW_PROJECT_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} HOLLOW_PROJECT_VERSION_MINOR=${PROJECT_VERSION_MINOR} HOLLOW_PROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH})

hollow_add_test(HollowGeometryTests
    NAME Hollow.GeometryTests TIMEOUT 30
    SOURCES GeometryTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowImageContainerTests
    NAME Hollow.ImageContainerTests TIMEOUT 60
    SOURCES ImageContainerTests.cpp TestSupport.h TestFiles.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowImageLoaderTests
    NAME Hollow.ImageLoaderTests TIMEOUT 60 SERIAL
    SOURCES ImageLoaderTests.cpp TestSupport.h TestFiles.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowTextureRenderTests
    NAME Hollow.TextureRenderTests TIMEOUT 90 SERIAL
    SOURCES TextureRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h TestFiles.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowLightingMathTests
    NAME Hollow.LightingMathTests TIMEOUT 30
    SOURCES LightingMathTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowLightingRenderTests
    NAME Hollow.LightingRenderTests TIMEOUT 90 SERIAL
    SOURCES LightingRenderTests.cpp LightingOracle.h GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowMeshTests
    NAME Hollow.MeshTests TIMEOUT 120
    SOURCES MeshTests.cpp TestSupport.h TestFiles.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowMeshOptimizerTests
    NAME Hollow.MeshOptimizerTests TIMEOUT 120
    SOURCES MeshOptimizerTests.cpp TestSupport.h TestFiles.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowModelRenderTests
    NAME Hollow.ModelRenderTests TIMEOUT 120 SERIAL
    SOURCES ModelRenderTests.cpp LightingOracle.h GpuTestSupport.h RendererTestAccess.h TestSupport.h TestFiles.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowSceneTests
    NAME Hollow.SceneTests TIMEOUT 120
    SOURCES SceneTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowRenderQueueTests
    NAME Hollow.RenderQueueTests TIMEOUT 30
    SOURCES RenderQueueTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowAnimationTests
    NAME Hollow.AnimationTests TIMEOUT 30
    SOURCES AnimationTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowRuntimeConfigTests
    NAME Hollow.RuntimeConfigTests TIMEOUT 30
    SOURCES RuntimeConfigTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowAssetManifestTests
    NAME Hollow.AssetManifestTests TIMEOUT 30
    SOURCES AssetManifestTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowSceneRenderTests
    NAME Hollow.SceneRenderTests TIMEOUT 120 SERIAL
    SOURCES SceneRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowPhysicsTests
    NAME Hollow.PhysicsTests TIMEOUT 120
    SOURCES PhysicsTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowContactSolverTests
    NAME Hollow.ContactSolverTests TIMEOUT 120
    SOURCES ContactSolverTests.cpp SolverWorld.h TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowContactSolverBehaviourTests
    NAME Hollow.ContactSolverBehaviourTests TIMEOUT 300
    SOURCES ContactSolverBehaviourTests.cpp SolverWorld.h TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowPhysicsContactTests
    NAME Hollow.PhysicsContactTests TIMEOUT 120
    SOURCES PhysicsContactTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowShadowRenderTests
    NAME Hollow.ShadowRenderTests TIMEOUT 120 SERIAL
    SOURCES ShadowRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowPostProcessTests
    NAME Hollow.PostProcessTests TIMEOUT 90 SERIAL
    SOURCES PostProcessTests.cpp TestSupport.h GpuTestSupport.h RendererTestAccess.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowAshValleyGameTests
    NAME Hollow.AshValleyGameTests TIMEOUT 30
    SOURCES AshValleyGameTests.cpp "${PROJECT_SOURCE_DIR}/Game/AshValleyWorld.cpp" "${PROJECT_SOURCE_DIR}/Game/AshValleyWorld.h" TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowPlayerControllerTests
    NAME Hollow.PlayerControllerTests TIMEOUT 60
    SOURCES PlayerControllerTests.cpp "${PROJECT_SOURCE_DIR}/Game/PlayerController.cpp"
        "${PROJECT_SOURCE_DIR}/Game/PlayerController.h" TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowAshValleyRuntimeTests
    NAME Hollow.AshValleyRuntimeTests TIMEOUT 90 SERIAL
    SOURCES AshValleyRuntimeTests.cpp TestSupport.h TestFiles.h RendererTestAccess.h
    LIBRARIES AshValleyRuntime)

hollow_add_test(HollowNatureGeometryTests
    NAME Hollow.NatureGeometryTests TIMEOUT 30
    SOURCES NatureGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowNatureDetailPlanTests
    NAME Hollow.NatureDetailPlanTests TIMEOUT 30
    SOURCES NatureDetailPlanTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowRuralGeometryTests
    NAME Hollow.RuralGeometryTests TIMEOUT 30
    SOURCES RuralGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowValleyLandscapeTests
    NAME Hollow.ValleyLandscapeTests TIMEOUT 30
    SOURCES ValleyLandscapeTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowFogRenderTests
    NAME Hollow.FogRenderTests TIMEOUT 90 SERIAL
    SOURCES FogRenderTests.cpp LightingOracle.h GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowSkyRenderTests
    NAME Hollow.SkyRenderTests TIMEOUT 90 SERIAL
    SOURCES SkyRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowTownGeometryTests
    NAME Hollow.TownGeometryTests TIMEOUT 30
    SOURCES TownGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowTownPlanTests
    NAME Hollow.TownPlanTests TIMEOUT 30
    SOURCES TownPlanTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowNormalMapRenderTests
    NAME Hollow.NormalMapRenderTests TIMEOUT 90 SERIAL
    SOURCES NormalMapRenderTests.cpp LightingOracle.h GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowAntiAliasRenderTests
    NAME Hollow.AntiAliasRenderTests TIMEOUT 90 SERIAL
    SOURCES AntiAliasRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowVisibilityTests
    NAME Hollow.VisibilityTests TIMEOUT 30
    SOURCES VisibilityTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowSurfaceRenderTests
    NAME Hollow.SurfaceRenderTests TIMEOUT 90 SERIAL
    SOURCES SurfaceRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowVisibilityRenderTests
    NAME Hollow.VisibilityRenderTests TIMEOUT 90 SERIAL
    SOURCES VisibilityRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowVegetationPlanTests
    NAME Hollow.VegetationPlanTests TIMEOUT 45
    SOURCES VegetationPlanTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowArchitectureGeometryTests
    NAME Hollow.ArchitectureGeometryTests TIMEOUT 30
    SOURCES ArchitectureGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowVisualSettingsTests
    NAME Hollow.VisualSettingsTests TIMEOUT 30
    SOURCES VisualSettingsTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowStreetGeometryTests
    NAME Hollow.StreetGeometryTests TIMEOUT 30
    SOURCES StreetGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

hollow_add_test(HollowNeighborhoodGeometryTests
    NAME Hollow.NeighborhoodGeometryTests TIMEOUT 30
    SOURCES NeighborhoodGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowStreetDetailGeometryTests
    NAME Hollow.StreetDetailGeometryTests TIMEOUT 30
    SOURCES StreetDetailGeometryTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowTownDetailPlanTests
    NAME Hollow.TownDetailPlanTests TIMEOUT 30
    SOURCES TownDetailPlanTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)

# Manual QA tool: no hardware-dependent frame-time assertions in CTest.
hollow_add_test(HollowGpuProfilerTests
    NAME Hollow.GpuProfilerTests TIMEOUT 60 SERIAL
    SOURCES GpuProfilerTests.cpp TestSupport.h
    LIBRARIES Hollow::Engine)
hollow_add_test(HollowAshValleyObjAssetTests
    NAME Hollow.AshValleyObjAssetTests TIMEOUT 60
    SOURCES AshValleyObjAssetTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

add_executable(AshValleyVisualAudit AshValleyVisualAudit.cpp AshValleyVisualAccess.h RendererTestAccess.h TestFiles.h
    GpuProfilingBenchmark.cpp GpuProfilingBenchmark.h)
target_link_libraries(AshValleyVisualAudit PRIVATE AshValleyRuntime)
target_link_libraries(AshValleyVisualAudit PRIVATE dwmapi)
target_include_directories(AshValleyVisualAudit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(AshValleyVisualAudit PRIVATE /W4 /permissive- /utf-8)
endif()
add_dependencies(AshValleyVisualAudit HollowAssets)
set_target_properties(AshValleyVisualAudit PROPERTIES FOLDER Tools)

# Isolated production-material tree captures; this is an offline QA tool, not player content.
add_executable(AshValleyAuthoredAssetAudit AshValleyAuthoredAssetAudit.cpp AshValleyVisualAccess.h RendererTestAccess.h)
target_link_libraries(AshValleyAuthoredAssetAudit PRIVATE AshValleyRuntime)
target_include_directories(AshValleyAuthoredAssetAudit PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(AshValleyAuthoredAssetAudit PRIVATE /W4 /permissive- /utf-8)
endif()
add_dependencies(AshValleyAuthoredAssetAudit HollowAssets)
set_target_properties(AshValleyAuthoredAssetAudit PROPERTIES FOLDER Tools)

# Manual calibration: intentionally no hardware-dependent timing thresholds in CTest.
add_executable(GpuTimestampCalibration GpuTimestampCalibration.cpp)
target_link_libraries(GpuTimestampCalibration PRIVATE Hollow::Engine)
if(MSVC)
    target_compile_options(GpuTimestampCalibration PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(GpuTimestampCalibration PROPERTIES FOLDER Tools)

hollow_add_test(HollowForestPilotTests
    NAME Hollow.ForestPilotTests TIMEOUT 45
    SOURCES ForestPilotTests.cpp TestSupport.h
    LIBRARIES AshValleyGeometry)
hollow_add_test(HollowAuthoredContentTests
    NAME Hollow.AuthoredContentTests TIMEOUT 60
    SOURCES AuthoredContentTests.cpp TestSupport.h
    LIBRARIES Hollow::Engine)
