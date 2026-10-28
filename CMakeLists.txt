cmake_minimum_required(VERSION 3.24)

project(HollowEngine VERSION 1.1.0 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Hollow Engine supports Windows x64 only.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Configure an x64 build (Visual Studio: -A x64).")
endif()
if(MSVC AND NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "Hollow Engine requires the MSVC x64 architecture.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "Build configurations" FORCE)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

include(FetchContent)
set(SDL_SHARED ON CACHE BOOL "Build SDL as a shared library" FORCE)
set(SDL_STATIC OFF CACHE BOOL "Disable the unused static SDL library" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Disable SDL's test library" FORCE)
set(SDL_TESTS OFF CACHE BOOL "Disable SDL's test programs" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "Disable SDL's examples" FORCE)
set(SDL_DISABLE_INSTALL ON CACHE BOOL "Build SDL only for this project" FORCE)

# DirectX is owned by Hollow's renderer; SDL only supplies window/input/timing.
foreach(subsystem AUDIO GPU RENDER CAMERA JOYSTICK HAPTIC HIDAPI POWER SENSOR DIALOG TRAY)
    set(SDL_${subsystem} OFF CACHE BOOL "Unused in Hollow Engine 0.12" FORCE)
endforeach()
set(SDL_OPENGL OFF CACHE BOOL "Hollow uses DirectX 11" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "Hollow uses DirectX 11" FORCE)
set(SDL_VULKAN OFF CACHE BOOL "Hollow uses DirectX 11" FORCE)

FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.18/SDL3-3.4.18.tar.gz
    URL_HASH SHA256=9c75cf16330322c217dedd2e0609f1124f1b54b8633e763467b4684d0f4334a3
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(SDL3)

include(cmake/HollowMeshoptimizer.cmake)

add_subdirectory(Engine)
add_subdirectory(Game)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(Tests)
endif()

set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT HollowGame)
