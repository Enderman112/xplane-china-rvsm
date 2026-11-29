cmake_minimum_required(VERSION 3.20)

# X-Plane plugins are built as universal binaries on macOS. Set this before
# project() so the compiler is invoked with both architectures.
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)
endif()

project(ChinaRVSM VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(XP_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/SDK" CACHE PATH
    "Path to the extracted X-Plane SDK (the directory containing CHeaders)")
if(NOT EXISTS "${XP_SDK}/CHeaders/XPLM/XPLMPlugin.h")
  message(FATAL_ERROR "X-Plane SDK not found at ${XP_SDK}; pass -DXP_SDK=...")
endif()

if(WIN32)
  # Static CRT keeps the plugin independent of the VC++ redistributable.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(china_rvsm MODULE
  src/plugin.cpp
  src/airspace.cpp
)

target_compile_definitions(china_rvsm PRIVATE
  XPLM200=1 XPLM210=1 XPLM300=1 XPLM301=1 XPLM303=1 XPLM400=1
)
target_include_directories(china_rvsm PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${XP_SDK}/CHeaders/XPLM"
)

set_target_properties(china_rvsm PROPERTIES
  OUTPUT_NAME china_rvsm
  PREFIX ""
  SUFFIX ".xpl"
)

if(APPLE)
  target_compile_definitions(china_rvsm PRIVATE APL=1)
  find_library(XPLM_FRAMEWORK NAMES XPLM
    PATHS "${XP_SDK}/Libraries/Mac" NO_DEFAULT_PATH REQUIRED)
  find_library(OPENGL_FRAMEWORK OpenGL REQUIRED)
  find_library(COREFOUNDATION_FRAMEWORK CoreFoundation REQUIRED)
  target_link_libraries(china_rvsm PRIVATE
    "${XPLM_FRAMEWORK}" "${OPENGL_FRAMEWORK}" "${COREFOUNDATION_FRAMEWORK}")
  set_target_properties(china_rvsm PROPERTIES OUTPUT_NAME mac)
  add_custom_command(TARGET china_rvsm POST_BUILD
    COMMAND codesign --force --sign - "$<TARGET_FILE:china_rvsm>")
elseif(WIN32)
  target_compile_definitions(china_rvsm PRIVATE IBM=1)
  target_compile_options(china_rvsm PRIVATE /utf-8)
  target_link_libraries(china_rvsm PRIVATE
    "${XP_SDK}/Libraries/Win/XPLM_64.lib" opengl32)
  set_target_properties(china_rvsm PROPERTIES OUTPUT_NAME win)
else()
  target_compile_definitions(china_rvsm PRIVATE LIN=1)
  find_package(OpenGL REQUIRED)
  target_link_libraries(china_rvsm PRIVATE OpenGL::GL)
  set_target_properties(china_rvsm PROPERTIES OUTPUT_NAME lin)
endif()

# Keep the .xpl at a predictable path for CI and local installs.
set_target_properties(china_rvsm PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist"
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/dist")
foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(china_rvsm PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/dist"
    RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/dist"
    ARCHIVE_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}/dist")
endforeach()

install(TARGETS china_rvsm
  RUNTIME DESTINATION .
  LIBRARY DESTINATION .)

enable_testing()

add_executable(test_logic tests/test_logic.cpp src/airspace.cpp)
target_include_directories(test_logic PRIVATE src)
add_test(NAME logic COMMAND test_logic)

add_executable(test_assets tests/test_assets.cpp)
target_include_directories(test_assets PRIVATE src)
add_test(NAME assets COMMAND test_assets)
