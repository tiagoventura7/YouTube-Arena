cmake_minimum_required(VERSION 3.20)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
    endif()
endif()

project(YouTubeArena VERSION 1.0.0 LANGUAGES CXX)
set(YTA_VERSION_STRING "1.0.0-beta.4")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # Static CRT: the plugin DLL does not depend on a VC++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# FFGL SDK (Resolume) - pinned commit
# Override with -DFETCHCONTENT_SOURCE_DIR_FFGL=/path/to/ffgl for offline builds.
# ---------------------------------------------------------------------------
include(FetchContent)
set(FFGL_COMMIT 5b6e07840277df9ec35a228b9eb067636316350f)
FetchContent_Declare(ffgl
    URL https://github.com/resolume/ffgl/archive/${FFGL_COMMIT}.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_GetProperties(ffgl)
if(NOT ffgl_POPULATED)
    FetchContent_Populate(ffgl)
endif()
set(FFGL_LIB ${ffgl_SOURCE_DIR}/source/lib)

# ---------------------------------------------------------------------------
# Plugin
# ---------------------------------------------------------------------------
set(SOURCES
    src/YouTubeArena.cpp
    src/YouTubeArena.h
    src/Player.cpp
    src/Player.h
    src/MpvApi.cpp
    src/MpvApi.h
    src/Platform.cpp
    src/Platform.h
    src/StatusFont.h
    ${FFGL_LIB}/FFGLSDK.cpp
)

add_library(YouTubeArena MODULE ${SOURCES})

target_compile_definitions(YouTubeArena PRIVATE YTA_VERSION="${YTA_VERSION_STRING}")
target_include_directories(YouTubeArena PRIVATE
    ${FFGL_LIB}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mpv/include
)

if(WIN32)
    set(GLEW_DIR ${ffgl_SOURCE_DIR}/deps/glew-2.1.0)
    target_include_directories(YouTubeArena PRIVATE ${GLEW_DIR}/include)
    target_compile_definitions(YouTubeArena PRIVATE GLEW_STATIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(YouTubeArena PRIVATE ${GLEW_DIR}/lib/Release/x64/glew32s.lib opengl32)
    target_compile_options(YouTubeArena PRIVATE /W3 /MP /utf-8)
    set_target_properties(YouTubeArena PROPERTIES PREFIX "" SUFFIX ".dll")

elseif(APPLE)
    find_library(OPENGL_FRAMEWORK OpenGL REQUIRED)
    find_library(COCOA_FRAMEWORK Cocoa REQUIRED)
    find_library(CARBON_FRAMEWORK Carbon REQUIRED)
    target_link_libraries(YouTubeArena PRIVATE ${OPENGL_FRAMEWORK} ${COCOA_FRAMEWORK} ${CARBON_FRAMEWORK})
    target_compile_definitions(YouTubeArena PRIVATE GL_SILENCE_DEPRECATION)
    set_target_properties(YouTubeArena PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION bundle
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
        MACOSX_BUNDLE_GUI_IDENTIFIER com.tiagoventura.youtubearena
        MACOSX_BUNDLE_BUNDLE_NAME YouTubeArena
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    )

else()
    # Linux: only used as a compile check, Resolume does not run on Linux.
    find_package(OpenGL REQUIRED)
    find_package(GLEW REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(YouTubeArena PRIVATE GLEW::GLEW OpenGL::GL Threads::Threads ${CMAKE_DL_LIBS})
    set_target_properties(YouTubeArena PROPERTIES PREFIX "")
endif()

# ---------------------------------------------------------------------------
# Optional offscreen FFGL host for smoke tests (macOS / Linux)
# ---------------------------------------------------------------------------
option(YTA_BUILD_TEST_HOST "Build the offscreen FFGL test host" OFF)
if(YTA_BUILD_TEST_HOST AND NOT WIN32)
    add_executable(test_host tests/test_host.cpp)
    target_compile_features(test_host PRIVATE cxx_std_17)
    if(APPLE)
        target_link_libraries(test_host PRIVATE ${OPENGL_FRAMEWORK})
    else()
        find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
        target_link_libraries(test_host PRIVATE GLEW::GLEW OpenGL::OpenGL OpenGL::EGL ${CMAKE_DL_LIBS})
    endif()
endif()
