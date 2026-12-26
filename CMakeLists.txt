cmake_minimum_required(VERSION 3.21)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
endif()
if(NOT DEFINED VCPKG_TARGET_TRIPLET)
    # Static CRT: matches CommonLibSSE and SkyrimNet (its API passes std::string / std::function across the DLL edge).
    set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
endif()

project(SNChatbox VERSION 1.14.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Same dependency set Magelight UI builds CommonLibSSE-NG with (ports/commonlibsse-ng is its pinned overlay port).
find_package(directxtk CONFIG REQUIRED)
find_package(directxmath CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(CommonLibSSE CONFIG REQUIRED)

set(PLUGIN_NAME "${PROJECT_NAME}")
set(PLUGIN_AUTHOR "SNChatbox contributors")
set(RC_DESCRIPTION "SN Chatbox - persistent SkyrimNet chat window")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/version.rc @ONLY)

add_library(${PROJECT_NAME} SHARED
    src/main.cpp
    src/Config.cpp
    src/Chat.cpp
    src/UIState.cpp
    src/HostMagelight.cpp
    src/Hosts.cpp
    src/SkyNet.cpp
    src/GameCapture.cpp
    src/Input.cpp
    src/FMR.cpp
    src/Immersion.cpp
    src/Menu.cpp
    src/WorldChat.cpp
    src/Pictures.cpp
    src/Flare.cpp
    src/Snap.cpp
    src/Eyes.cpp
    src/Poses.cpp
    src/Slate.cpp
    src/PhotoMode.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/version.rc
)

target_include_directories(${PROJECT_NAME} PRIVATE
    src
    include/magelight
    include/skyrimnet
    include/smf
    include/phantasm
    include/stb
)

target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)

target_link_libraries(${PROJECT_NAME} PRIVATE
    CommonLibSSE::CommonLibSSE
    nlohmann_json::nlohmann_json
    delayimp
)

# CommonLib is built VR-capable; nothing here calls OpenVR, but never let a flat install need openvr_api.dll.
target_link_options(${PROJECT_NAME} PRIVATE "/DELAYLOAD:openvr_api.dll" "/IGNORE:4199")

target_compile_definitions(${PROJECT_NAME} PRIVATE
    PLUGIN_NAME="${PLUGIN_NAME}"
    PLUGIN_AUTHOR="${PLUGIN_AUTHOR}"
    PLUGIN_VERSION="${PROJECT_VERSION}"
    PLUGIN_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    PLUGIN_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    PLUGIN_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE   # wide-character Windows API
    _UNICODE
    _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /utf-8 /Zc:preprocessor /EHsc /wd4100)
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES
    OUTPUT_NAME "${PLUGIN_NAME}"
    PREFIX ""
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)
