cmake_minimum_required(VERSION 3.18)
project(pocket_writer LANGUAGES CXX ASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(WRITER_SANITIZE "Run host tests with address and UB checks" OFF)
if(WRITER_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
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

enable_testing()
add_executable(writer_tests
  tests/test_main.cpp tests/editor_test.cpp tests/pinyin_test.cpp tests/limits_test.cpp
  tests/storage_test.cpp tests/workspace_test.cpp tests/screen_test.cpp tests/keyboard_test.cpp
  tests/device_test.cpp src/device.cpp src/keyboard_panel.cpp)
target_include_directories(writer_tests PRIVATE src)
target_link_libraries(writer_tests PRIVATE host_files)
add_test(NAME writer COMMAND writer_tests)

add_executable(pocket-writer host/main.cpp)
target_link_libraries(pocket-writer PRIVATE host_files)

find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
add_test(NAME api COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_api.py")
add_test(NAME sync COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sync.py")
set_tests_properties(api sync PROPERTIES ENVIRONMENT "WRITER_EXE=$<TARGET_FILE:pocket-writer>" TIMEOUT 45)

add_executable(editor_stress tests/editor_stress.cpp)
target_link_libraries(editor_stress PRIVATE writer)
add_test(NAME editor_stress COMMAND editor_stress)
set_tests_properties(editor_stress PROPERTIES TIMEOUT 45)
