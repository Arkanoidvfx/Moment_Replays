cmake_minimum_required(VERSION 3.24)
project(moment-replays VERSION 2.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(/utf-8 /W3 /permissive- /MP)
add_compile_definitions(UNICODE _UNICODE NOMINMAX _CRT_SECURE_NO_WARNINGS)

# Everything that needs neither OBS nor Qt: the logic the unit tests cover.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h)
add_library(mr_core STATIC ${CORE_SOURCES})
target_include_directories(mr_core PUBLIC src/core third_party)
target_link_libraries(mr_core PUBLIC winmm bcrypt winhttp)

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
if(TEST_SOURCES)
  add_executable(mr_tests ${TEST_SOURCES})
  target_link_libraries(mr_tests PRIVATE mr_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/audio_probe.cpp")
  add_executable(audio_probe tools/audio_probe.cpp) # core/appaudio without OBS: tools/audio_test.py
  target_link_libraries(audio_probe PRIVATE mr_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/trim_probe.cpp")
  add_executable(trim_probe tools/trim_probe.cpp) # core/avtrim with a given OBS's FFmpeg
  target_link_libraries(trim_probe PRIVATE mr_core)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/parity.cpp")
  add_executable(mr_parity tools/parity.cpp)
  target_link_libraries(mr_parity PRIVATE mr_core)
endif()

option(MR_BUILD_PLUGIN "Build the OBS plugin (needs .deps: OBS headers, import libraries, Qt)" ON)
if(MR_BUILD_PLUGIN)
  set(DEPS ${CMAKE_SOURCE_DIR}/.deps)
  set(OBS_SRC ${DEPS}/obs-studio-30.0.0) # the oldest OBS the plugin loads in
  list(PREPEND CMAKE_PREFIX_PATH ${DEPS}/qt6)
  find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
  set(CMAKE_AUTOMOC ON)

  file(GLOB PLUGIN_SOURCES CONFIGURE_DEPENDS src/obs/*.cpp src/obs/*.h src/ui/*.cpp src/ui/*.h)
  add_library(moment-replays MODULE ${PLUGIN_SOURCES})
  file(GLOB LOCALE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/*.json")
  qt_add_resources(moment-replays "moment_replays_locales"
    PREFIX "/moment-replays/locale"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/data/locale"
    FILES ${LOCALE_FILES})
  # Pictures added after 2.0.10 live in the DLL: an update brings only the DLL and the manifest (SHA256.json).
  qt_add_resources(moment-replays "moment_replays_pictures"
    PREFIX "/moment-replays"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/res"
    FILES res/Moment_Player_Logo.png res/Moment_Player_Logo@2x.png res/Moment_Timeline_Marks.png)
  target_include_directories(moment-replays PRIVATE src ${OBS_SRC}/libobs ${OBS_SRC}/UI/obs-frontend-api)
  target_link_directories(moment-replays PRIVATE ${DEPS}/implib)
  target_link_libraries(moment-replays PRIVATE mr_core obs obs-frontend-api Qt6::Core Qt6::Gui Qt6::Widgets)

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/tdr_plugin.cpp")
    add_library(mr-test-tdr MODULE tools/tdr_plugin.cpp) # test only: hangs OBS's graphics device (live_test.py deviceloss)
    target_include_directories(mr-test-tdr PRIVATE ${OBS_SRC}/libobs)
    target_link_directories(mr-test-tdr PRIVATE ${DEPS}/implib)
    target_link_libraries(mr-test-tdr PRIVATE obs d3dcompiler)
  endif()
endif()
