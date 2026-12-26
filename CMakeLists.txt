cmake_minimum_required(VERSION 3.18)
project(pocket_writer LANGUAGES CXX ASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(WRITER_SANITIZE "Run host tests with address and UB checks" OFF)
if(WRITER_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(writer STATIC
  core/keyboard.cpp core/sync_server.cpp
  lib/BleKeyboardHost/src/HidKeymap.cpp lib/BleKeyboardHost/src/KeyboardReports.cpp
  core/assets.S core/storage.cpp core/workspace.cpp core/layout.cpp core/screen.cpp
  core/editor/command.cpp core/editor/editor.cpp core/editor/engine.cpp
  core/editor/input.cpp core/editor/motion.cpp core/editor/punctuation.cpp
  core/editor/repeat.cpp core/editor/visual.cpp)
target_include_directories(writer PUBLIC core core/editor lib/BleKeyboardHost/include)
target_compile_options(writer PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic;-fno-exceptions>)
set(assets "${CMAKE_CURRENT_SOURCE_DIR}/assets")
set(web "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html")
set_property(SOURCE core/assets.S PROPERTY COMPILE_DEFINITIONS
  "WEB_FILE=\"${web}\""
  "PINYIN_FILE=\"${assets}/pinyin.bin\"" "FONT_FILE=\"${assets}/font.bin\"")
set_property(SOURCE core/assets.S PROPERTY OBJECT_DEPENDS "${assets}/pinyin.bin;${assets}/font.bin;${web}")

if(NOT APPLE)
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  target_link_libraries(writer PRIVATE OpenSSL::Crypto)
endif()

add_library(host_files STATIC host/host_files.cpp)
target_include_directories(host_files PUBLIC host)
target_link_libraries(host_files PUBLIC writer)

add_library(virtual_x4 STATIC host/local_radios.cpp src/device.cpp src/keyboard_panel.cpp)
target_include_directories(virtual_x4 PUBLIC src)
target_link_libraries(virtual_x4 PUBLIC host_files)

enable_testing()
add_executable(writer_tests
  tests/test_main.cpp tests/editor_test.cpp tests/pinyin_test.cpp tests/limits_test.cpp
  tests/storage_test.cpp tests/workspace_test.cpp tests/screen_test.cpp tests/keyboard_test.cpp
  tests/device_test.cpp)
target_link_libraries(writer_tests PRIVATE virtual_x4)
add_test(NAME writer COMMAND writer_tests)

add_executable(recovery_tests tests/test_main.cpp tests/recovery/recovery_test.cpp src/boot_recovery.cpp)
target_include_directories(recovery_tests PRIVATE tests/recovery tests src)
add_test(NAME recovery COMMAND recovery_tests)

add_executable(pocket-writer host/main.cpp)
target_link_libraries(pocket-writer PRIVATE virtual_x4)

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
add_test(NAME usb_inventory COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_usb.py")
add_test(NAME api COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_api.py")
add_test(NAME sync COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sync.py")
set_tests_properties(api sync PROPERTIES ENVIRONMENT "WRITER_EXE=$<TARGET_FILE:pocket-writer>" TIMEOUT 45)

add_executable(ime_eval EXCLUDE_FROM_ALL host/ime_eval.cpp)
target_link_libraries(ime_eval PRIVATE writer)

add_executable(editor_stress tests/editor_stress.cpp)
target_link_libraries(editor_stress PRIVATE writer)
add_test(NAME editor_stress COMMAND editor_stress)
set_tests_properties(editor_stress PROPERTIES TIMEOUT 45)

option(WRITER_SIMULATOR "Build an interactive X4 preview with SDL2" OFF)
if(WRITER_SIMULATOR)
  find_package(SDL2 CONFIG REQUIRED)
  add_library(simulator STATIC host/simulator.cpp)
  target_link_libraries(simulator PUBLIC virtual_x4 SDL2::SDL2)
  add_executable(pocket-writer-sim host/sim_main.cpp)
  target_link_libraries(pocket-writer-sim PRIVATE simulator)
  add_executable(simulator_tests tests/test_main.cpp tests/simulator_test.cpp)
  target_link_libraries(simulator_tests PRIVATE simulator)
  add_test(NAME simulator COMMAND simulator_tests)
  set_tests_properties(simulator PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy" TIMEOUT 20)
endif()

option(WRITER_CARD_TESTS "Test the firmware card adapter with PlatformIO's SdFat" OFF)
if(WRITER_CARD_TESTS)
  set(sdfat "${CMAKE_CURRENT_SOURCE_DIR}/.pio/libdeps/x4/SdFat/src")
  if(NOT EXISTS "${sdfat}/SdFatConfig.h")
    message(FATAL_ERROR "Run make firmware first to install the pinned SdFat")
  endif()
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_sdfat.py"
    RESULT_VARIABLE patch_result)
  if(NOT patch_result EQUAL 0)
    message(FATAL_ERROR "Could not prepare the pinned SdFat")
  endif()
  file(GLOB card_sources "${sdfat}/common/*.cpp" "${sdfat}/FatLib/*.cpp"
    "${sdfat}/ExFatLib/*.cpp" "${sdfat}/FsLib/*.cpp")
  add_executable(card_tests tests/test_main.cpp tests/card/card_test.cpp src/sd_files.cpp ${card_sources})
  target_include_directories(card_tests PRIVATE tests/card tests src "${sdfat}")
  target_compile_options(card_tests PRIVATE -include compat.h)
  target_compile_definitions(card_tests PRIVATE ENABLE_ARDUINO_FEATURES=0 ENABLE_ARDUINO_SERIAL=0
    ENABLE_ARDUINO_STRING=0 USE_BLOCK_DEVICE_INTERFACE=1 SPI_DRIVER_SELECT=3
    DESTRUCTOR_CLOSES_FILE=1 USE_UTF8_LONG_NAMES=1 USE_FCNTL_H=1 USE_SEPARATE_FAT_CACHE=1)
  target_link_libraries(card_tests PRIVATE writer)
  add_test(NAME card COMMAND card_tests)
endif()
