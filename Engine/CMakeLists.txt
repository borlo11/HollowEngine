# Prefer FXC from the selected Windows SDK; a cache override also supports custom SDK installs.
cmake_host_system_information(RESULT hollow_windows_kits_root
    QUERY WINDOWS_REGISTRY "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots"
    VALUE KitsRoot10
    VIEW 32_64
)
set(hollow_sdk_roots "${hollow_windows_kits_root}" "$ENV{WindowsSdkDir}")
foreach(program_files_root "$ENV{ProgramFiles\(x86\)}" "$ENV{PROGRAMFILES_X86}")
    if(program_files_root)
        list(APPEND hollow_sdk_roots "${program_files_root}/Windows Kits/10")
    endif()
endforeach()
list(APPEND hollow_sdk_roots "C:/Program Files (x86)/Windows Kits/10")
set(hollow_sdk_versions
    "${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}"
    "$ENV{WindowsSDKVersion}"
    "${CMAKE_SYSTEM_VERSION}"
)
set(hollow_fxc_hints)
foreach(sdk_root IN LISTS hollow_sdk_roots)
    if(sdk_root)
        file(TO_CMAKE_PATH "${sdk_root}" sdk_root)
        foreach(sdk_version IN LISTS hollow_sdk_versions)
            string(REGEX REPLACE "[/\\\\]+$" "" sdk_version "${sdk_version}")
            if(sdk_version)
                list(APPEND hollow_fxc_hints "${sdk_root}/bin/${sdk_version}/x64")
            endif()
        endforeach()
        list(APPEND hollow_fxc_hints "${sdk_root}/bin/x64")
    endif()
endforeach()
find_program(HOLLOW_FXC NAMES fxc.exe fxc
    HINTS ${hollow_fxc_hints}
    DOC "Path to the Windows SDK FXC shader compiler"
)
if(NOT HOLLOW_FXC OR NOT EXISTS "${HOLLOW_FXC}" OR IS_DIRECTORY "${HOLLOW_FXC}")
    message(FATAL_ERROR
        "FXC was not found. Install the Windows SDK shader compiler, or configure with "
        "-DHOLLOW_FXC:FILEPATH=\"C:/path/to/Windows Kits/10/bin/<sdk-version>/x64/fxc.exe\"."
    )
endif()
message(STATUS "Hollow shader compiler: ${HOLLOW_FXC}")

set(hollow_shader_directory "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>")
set(hollow_shader_headers)
foreach(shader_stage Vertex Pixel)
    if(shader_stage STREQUAL "Vertex")
        set(shader_profile vs_5_0)
    else()
        set(shader_profile ps_5_0)
    endif()
    set(shader_source "${CMAKE_CURRENT_SOURCE_DIR}/Renderer/Shaders/Colored${shader_stage}.hlsl")
    set(shader_header "${hollow_shader_directory}/Colored${shader_stage}Shader.h")
    add_custom_command(
        OUTPUT "${shader_header}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${hollow_shader_directory}"
        COMMAND "${HOLLOW_FXC}" /nologo /Ges /WX /T ${shader_profile} /E main
            "$<IF:$<CONFIG:Debug>,/Od;/Zi,/O3>"
            /Fh "${shader_header}" /Vn HollowColored${shader_stage}Shader "${shader_source}"
        DEPENDS "${shader_source}" "${HOLLOW_FXC}"
        COMMENT "Compiling Hollow ${shader_stage} shader"
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
    list(APPEND hollow_shader_headers "${shader_header}")
endforeach()
add_custom_target(HollowShaders DEPENDS ${hollow_shader_headers})
set_target_properties(HollowShaders PROPERTIES FOLDER Engine)

# HollowCore: everything that needs neither Direct3D, SDL nor any other Windows API - result types,
# asset paths/cache/mip generation, the OBJ/MTL parsers and model loader, lighting math and
# constant-buffer layouts, render-facing data types, the camera, the scene/entity system and the collision/physics
# solver. It is built (and its tests run) without a
# GPU or a window.
add_library(HollowCore STATIC
    Assets/AssetCache.h
    Assets/AssetPath.cpp
    Assets/AssetPath.h
    Assets/AssetResolver.cpp
    Assets/AssetResolver.h
    Assets/ImageContainer.cpp
    Assets/ImageContainer.h
    Assets/ImageData.cpp
    Assets/ImageData.h
    Assets/MeshData.cpp
    Assets/MeshData.h
    Assets/MipChain.cpp
    Assets/MipChain.h
    Assets/ModelLoader.cpp
    Assets/ModelLoader.h
    Assets/MtlParser.cpp
    Assets/MtlParser.h
    Assets/ObjParser.cpp
    Assets/ObjParser.h
    Assets/TextScan.cpp
    Assets/TextScan.h
    Core/FrameClock.cpp
    Core/FrameClock.h
    Core/Logger.cpp
    Core/Logger.h
    Core/Result.cpp
    Core/Result.h
    Core/Version.h
    Physics/Aabb.cpp
    Physics/Aabb.h
    Physics/BodySolver.cpp
    Physics/BodySolver.h
    Physics/FixedStep.cpp
    Physics/FixedStep.h
    Physics/PhysicsWorld.cpp
    Physics/PhysicsWorld.h
    Renderer/ColoredVertex.h
    Renderer/FrameMatrices.h
    Renderer/Lighting.h
    Renderer/LightingMath.cpp
    Renderer/LightingMath.h
    Renderer/Model.cpp
    Renderer/Model.h
    Renderer/RenderHandles.h
    Renderer/RenderItem.h
    Renderer/ShaderConstants.h
    Renderer/TextureTypes.h
    World/Camera.cpp
    World/Camera.h
    World/Scene.cpp
    World/Scene.h
    World/Transform.cpp
    World/Transform.h
)
add_library(Hollow::Core ALIAS HollowCore)
target_include_directories(HollowCore PUBLIC "${PROJECT_SOURCE_DIR}")
target_compile_features(HollowCore PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(HollowCore PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowCore PROPERTIES FOLDER Engine)

# HollowEngine: window/input/application, the Direct3D 11 renderer and the Windows-specific asset
# loading (WIC). Links HollowCore publicly, so consumers of Hollow::Engine get both.
add_library(HollowEngine STATIC
    Assets/AssetLocator.cpp
    Assets/AssetLocator.h
    Assets/AssetManager.cpp
    Assets/AssetManager.h
    Assets/ImageLoader.cpp
    Assets/ImageLoader.h
    Core/Application.cpp
    Core/Application.h
    Core/Input.cpp
    Core/Input.h
    Core/SdlContext.cpp
    Core/SdlContext.h
    Core/Window.cpp
    Core/Window.h
    Renderer/D3D11Renderer.cpp
    Renderer/D3D11Renderer.h
    Renderer/IndexBuffer.h
    Renderer/Material.h
    Renderer/Mesh.h
    Renderer/Texture.h
    Renderer/VertexBuffer.h
    Renderer/Shaders/ColoredVertex.hlsl
    Renderer/Shaders/ColoredPixel.hlsl
    ${hollow_shader_headers}
)
add_library(Hollow::Engine ALIAS HollowEngine)
add_dependencies(HollowEngine HollowShaders)
set_source_files_properties(
    Renderer/Shaders/ColoredVertex.hlsl
    Renderer/Shaders/ColoredPixel.hlsl
    PROPERTIES HEADER_FILE_ONLY TRUE
)

target_include_directories(HollowEngine PRIVATE "${hollow_shader_directory}")
target_link_libraries(HollowEngine PUBLIC Hollow::Core SDL3::SDL3)
target_link_libraries(HollowEngine PRIVATE d3d11 dxgi windowscodecs ole32)
target_compile_definitions(HollowEngine PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_features(HollowEngine PUBLIC cxx_std_20)
if(MSVC)
    target_compile_options(HollowEngine PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowEngine PROPERTIES FOLDER Engine)

# Runtime content: the repository's Assets/ folder is copied next to the executables
# (<build>/bin/<config>/Assets), which is where AssetLocator looks. Targets that run with assets
# depend on HollowAssets. Files deleted from the source folder stay in the build folder until it is
# cleaned; the copy never touches the source tree.
add_custom_target(HollowAssets ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${PROJECT_SOURCE_DIR}/Assets" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Assets"
    COMMENT "Copying Assets to the runtime directory"
    VERBATIM
)
set_target_properties(HollowAssets PROPERTIES FOLDER Engine)
