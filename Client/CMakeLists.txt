# x64 SDL3 + bgfx game client. See BUILD-CMAKE.md.

cmake_minimum_required(VERSION 3.25)
project(TClient LANGUAGES C CXX)
if(WIN32)
    enable_language(RC)
endif()

include(cmake/TClientCommon.cmake)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# bgfx, bx and bimg for the bgfx render backend (Lib/3rdParty/bgfx.cmake/VERSION.txt).
# Only the libraries: the shader compiler is a separate 64-bit build (build-shaderc.ps1).
set(BGFX_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_BIN2C OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_GEOMETRY OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_TEXTURE OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BGFX_INSTALL OFF CACHE BOOL "" FORCE)
set(BGFX_CUSTOM_TARGETS OFF CACHE BOOL "" FORCE)
set(BGFX_CONFIG_VIDEO OFF CACHE BOOL "" FORCE)
# The engine calls the render layer from its main thread and its loader thread itself.
set(BGFX_CONFIG_MULTITHREADED OFF CACHE BOOL "" FORCE)
add_subdirectory("${TCLIENT_LIB_3RD}/bgfx.cmake" bgfx EXCLUDE_FROM_ALL)
# Each text string of the engine is its own texture: a busy town goes past bgfx's 4096.
target_compile_definitions(bgfx PRIVATE BGFX_CONFIG_MAX_TEXTURES=16384)

# SDL3 for the window, its events and the text input (Lib/3rdParty/SDL3/VERSION.txt). A static
# library with only the subsystems the client uses: audio is miniaudio, rendering is bgfx.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
foreach(_SDL_SUB AUDIO GPU RENDER CAMERA JOYSTICK HAPTIC HIDAPI SENSOR DIALOG TRAY)
    set(SDL_${_SDL_SUB} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${TCLIENT_LIB_3RD}/SDL3" SDL3 EXCLUDE_FROM_ALL)
add_subdirectory("${TCLIENT_LIB_OWN}/TCML/TCML" TCML)
add_subdirectory("${TCLIENT_LIB_OWN}/Engine Lib/Engine Lib" EngineLib)
add_subdirectory("${TCLIENT_LIB_OWN}/TComp/TComp" TComp)
add_subdirectory("${TCLIENT_LIB_OWN}/TChart/TChart" TChart)
option(TCLIENT_DEPLOY_TO_GAME "Deploy TClient.exe to Game/x64 (Windows) or Game (Linux)" OFF)
add_subdirectory(TClient)

if(WIN32)
    add_executable(WorldShaderTest EXCLUDE_FROM_ALL tests/WorldShaderTest.cpp tests/AntialiasTest.cpp)
    target_compile_features(WorldShaderTest PRIVATE cxx_std_20)
    target_include_directories(WorldShaderTest PRIVATE "${TCLIENT_LIB_OWN}/Engine Lib/Engine Lib")
    target_link_libraries(WorldShaderTest PRIVATE bgfx)

    add_executable(ResizeTest EXCLUDE_FROM_ALL tests/ResizeTest.cpp "${TCLIENT_LIB_OWN}/GameConfig/GameConfig.cpp")
    target_compile_features(ResizeTest PRIVATE cxx_std_20)
    target_link_libraries(ResizeTest PRIVATE tclient_options EngineLib TComp TChart bgfx d3d12 strmiids)
endif()
