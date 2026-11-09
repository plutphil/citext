cmake_minimum_required(VERSION 3.16)
project(citetext CXX)
include(CTest)

option(BUILD_BENCHMARKS "Build the backend benchmark executable" ON)
option(EDITOR_ENABLE_OPENGL "Build GL support into citetext" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
  find_package(Freetype REQUIRED)
else()
  find_package(PkgConfig REQUIRED)
  find_package(X11 REQUIRED)
  pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
endif()

if(BUILD_BENCHMARKS AND NOT WIN32)
  find_package(OpenGL REQUIRED)
  pkg_check_modules(BENCH_DEPS REQUIRED IMPORTED_TARGET sdl2 glfw3 freetype2 cairo x11)
  add_executable(bench
    benchmarks/bench_main.cpp
    src/window_sdl.cpp
    src/window_glfw.cpp
    src/window_x11.cpp
    src/text_cpu.cpp
    src/text_pixel.cpp
    src/text_gl.cpp)
  target_link_libraries(bench PRIVATE PkgConfig::BENCH_DEPS OpenGL::GL)
  target_compile_options(bench PRIVATE -Wall -Wextra)
endif()

if(EDITOR_ENABLE_OPENGL)
  set(EDITOR_OPENGL_VALUE 1)
else()
  set(EDITOR_OPENGL_VALUE 0)
endif()

function(configure_editor_module target)
  target_include_directories(${target}
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_definitions(${target} PUBLIC EDITOR_ENABLE_OPENGL=${EDITOR_OPENGL_VALUE})
  target_compile_options(${target} PRIVATE -Wall -Wextra)
endfunction()

add_library(editor_renderer STATIC
  src/editor_render.cpp
  src/editor_renderer.cpp
  src/editor_renderer_gl.cpp
  src/editor_renderer_software.cpp)
add_library(editor_runtime STATIC
  src/editor_core.cpp
  src/editor_file_dialog.cpp
  src/editor_input.cpp
  src/editor_api.cpp)

if(WIN32)
  add_library(editor_platform STATIC
    src/editor_window_win32.cpp
    src/editor_input_win32.cpp)
  target_link_libraries(editor_platform PRIVATE user32 gdi32 comdlg32)
  target_link_libraries(editor_renderer PRIVATE Freetype::Freetype)
  target_link_libraries(editor_runtime PRIVATE Freetype::Freetype user32 gdi32 comdlg32 shell32 ole32)
else()
  add_library(editor_platform STATIC
    src/editor_window_x11.cpp
    src/editor_input_x11.cpp)
  target_link_libraries(editor_platform PRIVATE X11::X11 ${X11_Xext_LIB})
  target_link_libraries(editor_renderer PRIVATE PkgConfig::FREETYPE X11::X11 ${X11_Xext_LIB})
  target_link_libraries(editor_runtime PRIVATE PkgConfig::FREETYPE X11::X11 ${X11_Xext_LIB})
endif()

configure_editor_module(editor_platform)
configure_editor_module(editor_renderer)
configure_editor_module(editor_runtime)

if(EDITOR_ENABLE_OPENGL)
  if(WIN32)
    target_link_libraries(editor_platform PRIVATE opengl32)
    target_link_libraries(editor_renderer PRIVATE opengl32)
  else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(editor_platform PRIVATE OpenGL::GL)
    target_link_libraries(editor_renderer PRIVATE OpenGL::GL)
  endif()
endif()

target_link_libraries(editor_runtime PUBLIC editor_platform editor_renderer)

if(BUILD_TESTING AND NOT WIN32)
  add_executable(editor_input_tests tests/editor_input_tests.cpp)
  target_include_directories(editor_input_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(editor_input_tests PRIVATE editor_runtime)
  target_compile_options(editor_input_tests PRIVATE -Wall -Wextra)
  add_test(NAME editor_input_tests COMMAND editor_input_tests)
endif()

if(BUILD_TESTING AND WIN32)
  add_executable(editor_win32_tests tests/editor_win32_tests.cpp)
  target_include_directories(editor_win32_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(editor_win32_tests PRIVATE editor_runtime)
  target_compile_options(editor_win32_tests PRIVATE -Wall -Wextra)
  if(MINGW)
    target_link_options(editor_win32_tests PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_test(NAME editor_win32_tests COMMAND editor_win32_tests)
endif()

if(BUILD_TESTING)
  add_executable(editor_ui_replay tests/editor_ui_replay.cpp)
  target_include_directories(editor_ui_replay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_link_libraries(editor_ui_replay PRIVATE editor_runtime)
  target_compile_options(editor_ui_replay PRIVATE -Wall -Wextra)
  if(MINGW)
    target_link_options(editor_ui_replay PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
endif()

add_executable(citetext src/lazy_gl_editor.cpp)
target_include_directories(citetext PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(citetext PRIVATE editor_runtime)
target_compile_options(citetext PRIVATE -Wall -Wextra)
if(EDITOR_ENABLE_OPENGL)
  target_compile_definitions(citetext PRIVATE EDITOR_ENABLE_OPENGL=1)
else()
  target_compile_definitions(citetext PRIVATE EDITOR_ENABLE_OPENGL=0)
endif()
if(MINGW)
  target_link_options(citetext PRIVATE -static -static-libgcc -static-libstdc++)
endif()
