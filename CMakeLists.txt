cmake_minimum_required(VERSION 3.20)
project(quill LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(QUILL_STRESS_GC "Run the garbage collector on every allocation" OFF)
option(QUILL_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

add_executable(quill
  src/main.cpp src/lexer.cpp src/parser.cpp src/compiler.cpp src/value.cpp src/vm.cpp)
target_compile_options(quill PRIVATE -Wall -Wextra -Wpedantic)

if(QUILL_STRESS_GC)
  target_compile_definitions(quill PRIVATE QUILL_STRESS_GC)
endif()
if(QUILL_SANITIZE)
  target_compile_options(quill PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
  target_link_options(quill PRIVATE -fsanitize=address,undefined)
endif()

enable_testing()
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME language-tests
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/run_tests.py $<TARGET_FILE:quill> ${CMAKE_SOURCE_DIR}/tests)
