cmake_minimum_required(VERSION 3.20)
project(HashTablesUnderPressure LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(HP_WITH_LIBS  "Fetch Abseil, tsl::robin_map, libcuckoo" ON)
option(HP_SANITIZE   "ASan (+UBSan where supported)" OFF)
option(HP_INSTRUMENT "Count probes (never use this build for timing)" OFF)
option(HP_NATIVE     "-march=native (faster, less portable)" OFF)

add_compile_definitions(NOMINMAX)

if(HP_SANITIZE)
  if(MSVC)
    add_compile_options(/fsanitize=address /Zi)
  else()
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined
                        -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()

if(HP_INSTRUMENT)
  add_compile_definitions(HP_INSTRUMENT=1)
endif()

if(HP_NATIVE AND NOT MSVC)
  add_compile_options(-march=native)
endif()

if(HP_WITH_LIBS)
  include(FetchContent)
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)
  set(ABSL_BUILD_TESTING OFF CACHE BOOL "" FORCE)
  set(ABSL_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(abseil
    GIT_REPOSITORY https://github.com/abseil/abseil-cpp.git GIT_TAG 20240116.2 GIT_SHALLOW TRUE)
  FetchContent_Declare(robin_map
    GIT_REPOSITORY https://github.com/Tessil/robin-map.git GIT_TAG v1.3.0 GIT_SHALLOW TRUE
    SOURCE_SUBDIR _headers_only)
  FetchContent_Declare(libcuckoo
    GIT_REPOSITORY https://github.com/efficient/libcuckoo.git GIT_TAG v0.3.1 GIT_SHALLOW TRUE
    SOURCE_SUBDIR _headers_only)
  FetchContent_MakeAvailable(abseil robin_map libcuckoo)
  find_package(Threads REQUIRED)
  if(MINGW AND TARGET absl_time_zone)
    target_compile_options(absl_time_zone PRIVATE -include winstring.h)
  endif()
endif()

if(MSVC)
  add_compile_options(/W4 /permissive- /EHsc)
else()
  add_compile_options(-Wall -Wextra)
endif()

string(TOUPPER "${CMAKE_BUILD_TYPE}" _bt)
set(HP_FLAGS_STR "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${_bt}}")

if(HP_NATIVE)
  string(APPEND HP_FLAGS_STR " -march=native")
endif()

if(HP_SANITIZE)
  string(APPEND HP_FLAGS_STR " [sanitize]")
endif()

if(HP_INSTRUMENT)
  string(APPEND HP_FLAGS_STR " [instrument]")
endif()

configure_file(cmake/build_info.hpp.in ${CMAKE_BINARY_DIR}/generated/hp/build_info.hpp @ONLY)

add_library(hp_alloc OBJECT src/alloc_counter.cpp)
target_include_directories(hp_alloc PUBLIC include)

function(hp_add_exe name)
  foreach(s ${ARGN})
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${s}")
      message(STATUS "skip ${name}: missing ${s}")
      return()
    endif()
  endforeach()
  add_executable(${name} ${ARGN} $<TARGET_OBJECTS:hp_alloc>)
  target_include_directories(${name} PRIVATE include ${CMAKE_BINARY_DIR}/generated)
  if(HP_WITH_LIBS)
    target_link_libraries(${name} PRIVATE absl::flat_hash_map Threads::Threads)
    target_include_directories(${name} SYSTEM PRIVATE ${robin_map_SOURCE_DIR}/include ${libcuckoo_SOURCE_DIR})
    target_compile_definitions(${name} PRIVATE HP_HAVE_LIBS=1)
  endif()
  if(WIN32)
    target_link_libraries(${name} PRIVATE psapi)
  endif()
endfunction()

hp_add_exe(hp_tests tests/test_main.cpp)
hp_add_exe(hp_bench benchmarks/bench_main.cpp)

enable_testing()

if(TARGET hp_tests)
  add_test(NAME correctness COMMAND hp_tests)
endif()
