cmake_minimum_required(VERSION 3.25)
project(FreedomDJ VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT WIN32)
  message(FATAL_ERROR "Freedom DJ targets Windows only.")
endif()

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
endif()

add_subdirectory(src/dsp)
add_subdirectory(src/fx)
add_subdirectory(src/engine)
add_subdirectory(src/analysis)
add_subdirectory(src/video)
add_subdirectory(src/ui)
add_subdirectory(tools/audiotest)
add_subdirectory(tools/cli)
add_subdirectory(tests)
