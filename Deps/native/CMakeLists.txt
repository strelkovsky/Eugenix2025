cmake_minimum_required(VERSION 3.24)
project(EugenixDependencies LANGUAGES C CXX)

include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_INSTALL OFF)
FetchContent_Declare(glfw
    URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01)
FetchContent_MakeAvailable(glfw)
include(Meshoptimizer.cmake)

set(BULLET_PHYSICS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../bullet")
file(STRINGS "${BULLET_PHYSICS_SOURCE_DIR}/VERSION" BULLET_VERSION LIMIT_COUNT 1)
add_subdirectory("${BULLET_PHYSICS_SOURCE_DIR}/src/LinearMath" LinearMath)
add_subdirectory("${BULLET_PHYSICS_SOURCE_DIR}/src/BulletCollision" BulletCollision)

set(FT_DISABLE_ZLIB ON CACHE BOOL "")
set(FT_DISABLE_BZIP2 ON CACHE BOOL "")
set(FT_DISABLE_PNG ON CACHE BOOL "")
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "")
set(FT_DISABLE_BROTLI ON CACHE BOOL "")
add_subdirectory(../freetype freetype)

set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS ON)
set(ASSIMP_BUILD_TESTS OFF CACHE BOOL "")
set(ASSIMP_BUILD_ASSIMP_TOOLS OFF CACHE BOOL "")
set(ASSIMP_INSTALL OFF CACHE BOOL "")
set(ASSIMP_WARNINGS_AS_ERRORS OFF CACHE BOOL "")
set(ASSIMP_BUILD_ZLIB ON CACHE BOOL "")
FetchContent_Declare(assimp
    URL https://codeload.github.com/assimp/assimp/tar.gz/refs/tags/v5.4.3
    URL_HASH SHA256=66dfbaee288f2bc43172440a55d0235dfc7bf885dda6435c038e8000e79582cb)
FetchContent_MakeAvailable(assimp)

# Keep the layout consumed by the VS2022 projects independent of vendor output names.
set(bundle "${CMAKE_BINARY_DIR}/bundle/$<CONFIG>")
add_custom_target(sandbox_dependencies
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${bundle}/lib" "${bundle}/bin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:glfw>" "${bundle}/lib/glfw3.lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:LinearMath>" "${bundle}/lib/LinearMath_Debug.lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:BulletCollision>" "${bundle}/lib/BulletCollision_Debug.lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:freetype>" "${bundle}/lib/freetype.lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_LINKER_FILE:assimp>" "${bundle}/lib/assimp-vc143-mt.lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:assimp>" "${bundle}/bin"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:meshoptimizer>" "${bundle}/lib/meshoptimizer.lib"
    DEPENDS glfw LinearMath BulletCollision freetype assimp meshoptimizer
    VERBATIM)
