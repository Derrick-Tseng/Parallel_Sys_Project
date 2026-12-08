cmake_minimum_required(VERSION 3.20)
project(queues C CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
  message(FATAL_ERROR "Don't run cmake in the repo root. Use `make`, `make tsan` or `make stats`.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)          # the SCQ ring code is C11
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # lets VS Code / clangd see the real flags
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(QUEUE_STATS "Count CAS and FAA operations inside queues" OFF)
set(SANITIZE "" CACHE STRING "Sanitizer to build with: thread, address, or empty")

find_package(Threads REQUIRED)

# Commit id baked into every CSV row ("-dirty" means uncommitted changes)
execute_process(
  COMMAND git describe --always --dirty --abbrev=7
  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
  OUTPUT_VARIABLE GIT_HASH
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET)
if(NOT GIT_HASH)
  set(GIT_HASH "unknown")
endif()

# Settings shared by every target
add_library(common INTERFACE)
target_include_directories(common INTERFACE ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/bench)
target_compile_options(common INTERFACE -Wall -Wextra -Wpedantic -g -fno-omit-frame-pointer)
target_compile_definitions(common INTERFACE GIT_HASH="${GIT_HASH}")
target_link_libraries(common INTERFACE Threads::Threads)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(common INTERFACE -march=native)   # server only, never on the Mac
endif()
# SCQ (authors' ring code in third_party/scq, our C glue in src/scq.c), built
# into every target that links `common`. SYSTEM hides warnings from their code.
if(EXISTS ${CMAKE_SOURCE_DIR}/src/scq.c)
  target_sources(common INTERFACE ${CMAKE_SOURCE_DIR}/src/scq.c)
  target_include_directories(common INTERFACE ${CMAKE_SOURCE_DIR}/src)
  target_include_directories(common SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/third_party/scq)
endif()

if(QUEUE_STATS)
  target_compile_definitions(common INTERFACE QUEUE_STATS)
endif()
if(SANITIZE)
  target_compile_options(common INTERFACE -fsanitize=${SANITIZE})
  target_link_options(common INTERFACE -fsanitize=${SANITIZE})
endif()

# Benchmark binary (built once its source files exist)
if(EXISTS ${CMAKE_SOURCE_DIR}/bench/main.cpp)
  add_executable(bench bench/main.cpp bench/harness.cpp)
  target_link_libraries(bench PRIVATE common)
endif()

# Tests
enable_testing()
if(SANITIZE STREQUAL "thread")
  set(STRESS_OPS 20000)      # TSan is slow; fewer operations per producer
else()
  set(STRESS_OPS 200000)
endif()

add_executable(fifo_test tests/fifo_test.cpp)
target_link_libraries(fifo_test PRIVATE common)
add_test(NAME fifo COMMAND fifo_test)

add_executable(stress_test tests/stress_test.cpp)
target_link_libraries(stress_test PRIVATE common)
add_test(NAME stress_1x1 COMMAND stress_test --producers 1 --consumers 1 --ops ${STRESS_OPS})
add_test(NAME stress_2x2 COMMAND stress_test --producers 2 --consumers 2 --ops ${STRESS_OPS})
add_test(NAME stress_4x4 COMMAND stress_test --producers 4 --consumers 4 --ops ${STRESS_OPS})
add_test(NAME stress_8x1 COMMAND stress_test --producers 8 --consumers 1 --ops ${STRESS_OPS})
add_test(NAME stress_1x8 COMMAND stress_test --producers 1 --consumers 8 --ops ${STRESS_OPS})

if(EXISTS ${CMAKE_SOURCE_DIR}/tests/node_pool_test.cpp)
  add_executable(node_pool_test tests/node_pool_test.cpp)
  target_link_libraries(node_pool_test PRIVATE common)
  add_test(NAME node_pool COMMAND node_pool_test)
endif()