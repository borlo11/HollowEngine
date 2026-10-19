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
    DEFINITIONS HOLLOW_PROJECT_VERSION_PATCH=${PROJECT_VERSION_PATCH})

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

hollow_add_test(HollowModelRenderTests
    NAME Hollow.ModelRenderTests TIMEOUT 120 SERIAL
    SOURCES ModelRenderTests.cpp LightingOracle.h GpuTestSupport.h RendererTestAccess.h TestSupport.h TestFiles.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowSceneTests
    NAME Hollow.SceneTests TIMEOUT 120
    SOURCES SceneTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)

hollow_add_test(HollowSceneRenderTests
    NAME Hollow.SceneRenderTests TIMEOUT 120 SERIAL
    SOURCES SceneRenderTests.cpp GpuTestSupport.h RendererTestAccess.h TestSupport.h
    LIBRARIES Hollow::Engine)

hollow_add_test(HollowPhysicsTests
    NAME Hollow.PhysicsTests TIMEOUT 120
    SOURCES PhysicsTests.cpp TestSupport.h
    LIBRARIES Hollow::Core)
