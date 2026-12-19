# The Flutter tooling requires that developers have CMake 3.14 or later
# installed. You should not increase this version, as doing so will cause
# the plugin to fail to compile for some customers of the plugin.
cmake_minimum_required(VERSION 3.14)

# Project-level configuration.
set(PROJECT_NAME "vpn_plugin")
project(${PROJECT_NAME} LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)

# Explicitly opt in to modern CMake behaviors to avoid warnings with recent
# versions of CMake.
cmake_policy(VERSION 3.14...3.25)

# This value is used when generating builds using this plugin, so it must
# not be changed.
set(PLUGIN_NAME "vpn_plugin_plugin")

# Any new source files that you add to the plugin should be added here.
list(APPEND PLUGIN_SOURCES
  "platform_api.g.cc"
  "linux_vpn_engine.cc"
  "stub_trusttunnel_transport.cc"
  "trusttunnel_transport.cc"
  "vpn_plugin.cc"
)

# Pigeon GObject codegen emits unused helper functions and parameters.
set_source_files_properties("platform_api.g.cc" PROPERTIES
  COMPILE_OPTIONS "-Wno-unused-parameter;-Wno-unused-function"
)

# === Tests ===
# These unit tests can be run from a terminal after configuring with
# -Dinclude_vpn_plugin_tests=ON. The block must be configured before
# add_library(): standalone builds have no Flutter (apply_standard_settings)
# and must return after building the test target.
if(include_vpn_plugin_tests)
set(TEST_RUNNER "${PROJECT_NAME}_test")
enable_testing()

# Add the Google Test dependency.
include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)
# Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
# Disable install commands for gtest so it doesn't end up in the bundle.
set(INSTALL_GTEST OFF CACHE BOOL "Disable installation of googletest" FORCE)

FetchContent_MakeAvailable(googletest)

# The plugin's exported API is not very useful for unit testing, so build the
# engine sources directly into the test binary rather than using the shared
# library. The tests inject a mock transport.
add_executable(${TEST_RUNNER}
  test/linux_vpn_engine_test.cc
  linux_vpn_engine.cc
  stub_trusttunnel_transport.cc
  trusttunnel_transport.cc
)
target_include_directories(${TEST_RUNNER} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(${TEST_RUNNER} PRIVATE
  GTest::gtest_main
  pthread
)

# Enable automatic test discovery.
include(GoogleTest)
gtest_discover_tests(${TEST_RUNNER})

# Stop here if configured standalone without the Flutter app wrapper.
if(NOT COMMAND apply_standard_settings)
  return()
endif()

endif()  # include_vpn_plugin_tests

# Define the plugin library target. Its name must not be changed (see comment
# on PLUGIN_NAME above).
add_library(${PLUGIN_NAME} SHARED
  ${PLUGIN_SOURCES}
)

# Apply a standard set of build settings that are configured in the
# application-level CMakeLists.txt. This can be removed for plugins that want
# full control over build settings.
apply_standard_settings(${PLUGIN_NAME})

# Symbols are hidden by default to reduce the chance of accidental conflicts
# between plugins. This should not be removed; any symbols that should be
# exported should be explicitly exported with the FLUTTER_PLUGIN_EXPORT macro.
set_target_properties(${PLUGIN_NAME} PROPERTIES
  CXX_VISIBILITY_PRESET hidden)
target_compile_definitions(${PLUGIN_NAME} PRIVATE FLUTTER_PLUGIN_IMPL)

# Source include directories and library dependencies. Add any plugin-specific
# dependencies here.
target_include_directories(${PLUGIN_NAME} INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(${PLUGIN_NAME} PRIVATE flutter)
target_link_libraries(${PLUGIN_NAME} PRIVATE PkgConfig::GTK)

# The fake transport is a local-UI helper only: it is compiled into the plugin
# and selected by the factory when the matching macro is defined.
option(VPN_PLUGIN_LINUX_MOCK_TRANSPORT
  "Use a fake VPN transport instead of the honest stub" OFF)
if(VPN_PLUGIN_LINUX_MOCK_TRANSPORT)
  target_sources(${PLUGIN_NAME} PRIVATE "mock_trusttunnel_transport.cc")
  target_compile_definitions(${PLUGIN_NAME} PRIVATE VPN_PLUGIN_LINUX_MOCK_TRANSPORT)
endif()

# List of absolute paths to libraries that should be bundled with the plugin.
# This list could contain prebuilt libraries, or libraries created by an
# external build triggered from this build file.
set(vpn_plugin_bundled_libraries
  ""
  PARENT_SCOPE
)
