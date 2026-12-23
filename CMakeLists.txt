# RAC2 XP: a native mod for OpenRAC's port of Ratchet & Clank: Going Commando (README.md).
cmake_minimum_required(VERSION 3.20)
project(rac2_xp LANGUAGES C CXX)

# The SDK sdk.lock pins (tools/fetch_sdk.py puts it in .sdk/), or OPENRAC_SDK=<an unpacked SDK>.
if(NOT OpenRACMod_DIR)
  if(DEFINED OPENRAC_SDK)
    set(OpenRACMod_DIR "${OPENRAC_SDK}/cmake")
  else()
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/sdk.lock" lock)
    string(JSON sdk_version GET "${lock}" version)
    set(OpenRACMod_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.sdk/openrac-mod-sdk-${sdk_version}/cmake")
    if(NOT EXISTS "${OpenRACMod_DIR}/OpenRACModConfig.cmake")
      message(FATAL_ERROR "No OpenRAC mod SDK ${sdk_version}: run python3 tools/fetch_sdk.py first")
    endif()
  endif()
endif()
find_package(OpenRACMod 1.34 REQUIRED)

if(MSVC)
  add_compile_options(/utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

openrac_add_mod(rac2_xp MANIFEST openrac-mod.json SOURCES src/mod.cpp src/tracker.cpp src/game.cpp)
set_target_properties(rac2_xp PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

include(CTest)
if(BUILD_TESTING)
  # The tests link the mod's own sources and play the game and the port themselves.
  add_executable(rac2_xp_test tests/xp_test.cpp src/mod.cpp src/tracker.cpp src/game.cpp)
  target_include_directories(rac2_xp_test PRIVATE src)
  target_link_libraries(rac2_xp_test PRIVATE OpenRAC::mod)
  set_target_properties(rac2_xp_test PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  add_test(NAME rac2_xp COMMAND rac2_xp_test)
endif()
