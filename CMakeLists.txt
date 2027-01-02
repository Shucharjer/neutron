cmake_minimum_required(VERSION 3.21)

if (NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 20 CACHE STRING "The C++ standard to use")
endif()

project(
  neutecs
  DESCRIPTION
    "A headers-only util library in C++20, including reflection, structures, and some magic."
  LANGUAGES CXX)

# CMake

list(INSERT CMAKE_MODULE_PATH 0 ${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules)

# options

option(NEUTECS_INCLUDE_HEADERS "View header files as source files" OFF)
option(NEUTECS_SINGLE_HEADER "Use the generated single-header distribution" OFF)
option(NEUTECS_INSTALL "Install neutecs" ON)
option(NEUTECS_BUILD_DOCS "Build documentation for neutecs" OFF)
option(NEUTECS_USES_STDEXEC "uses stdexec as execution control library implementation, which supports c++20" OFF)
option(NEUTECS_USES_BEMAN_EXECUTION "uses beman::execution as execution control library implementation, which needs a compiler that supports at least c++23" OFF)
option(NEUTECS_BUILD_MODULE "Build neutecs, std and the execution backend as C++20 named modules; the tests then import them" OFF)
option(BUILD_NEUTECS_TESTING "Build test for neutecs" OFF)
option(BUILD_NEUTECS_BENCHMARK "Build benchmark for neutecs" OFF)
option(BUILD_NEUTECS_EXAMPLES "Build examples for neutecs" OFF)

# configurate options

include(CheckCXXCompilerFlag)

set(NEUTECS_REFLECTION_FLAGS "")

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set(NEUTECS_REFLECTION_OPTION "-freflection")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  set(NEUTECS_REFLECTION_OPTION "-freflection-latest")
endif()

check_cxx_compiler_flag("-std=c++26" NEUTECS_CXX26_SUPPORTED)

if(NEUTECS_CXX26_SUPPORTED AND NEUTECS_REFLECTION_OPTION)
  set(NEUTECS_REFLECTION_CHECK_SOURCE_DIR
      "${CMAKE_CURRENT_BINARY_DIR}/neutecs_reflection_check_source")
  file(MAKE_DIRECTORY "${NEUTECS_REFLECTION_CHECK_SOURCE_DIR}")
  # The reflection header is <meta> in the standard, but p2996 Clang
  # toolchains may expose <experimental/meta> instead. Pre-include a shim
  # that picks whichever is available so one flag works for both layouts.
  set(NEUTECS_REFLECTION_PREINCLUDE
      "${CMAKE_CURRENT_BINARY_DIR}/neutecs_reflection_preinclude.hpp")
  file(WRITE "${NEUTECS_REFLECTION_PREINCLUDE}"
    "#if __has_include(<meta>)\n"
    "#include <meta>\n"
    "#elif __has_include(<experimental/meta>)\n"
    "#include <experimental/meta>\n"
    "#endif\n")
  file(WRITE "${NEUTECS_REFLECTION_CHECK_SOURCE_DIR}/CMakeLists.txt"
    "cmake_minimum_required(VERSION 3.21)\n"
    "project(neutecs_reflection_check LANGUAGES CXX)\n"
    "set(CMAKE_CXX_STANDARD 26)\n"
    "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
    "set(CMAKE_CXX_EXTENSIONS OFF)\n"
    "add_executable(neutecs_reflection_check neutecs_reflection_check.cpp)\n"
    "target_compile_options(neutecs_reflection_check PRIVATE ${NEUTECS_REFLECTION_OPTION} -include \"${NEUTECS_REFLECTION_PREINCLUDE}\")\n")
  file(WRITE "${NEUTECS_REFLECTION_CHECK_SOURCE_DIR}/neutecs_reflection_check.cpp"
    "#if !(__has_include(<meta>) || __has_include(<experimental/meta>))\n"
    "#error no reflection header found\n"
    "#endif\n"
    "#if !((defined(__cpp_lib_reflection) && __cpp_lib_reflection >= 202506L) || (defined(__has_feature) && __has_feature(reflection)))\n"
    "#error compiler reflection is not enabled\n"
    "#endif\n"
    "int main() { constexpr auto info = ^^int; }\n")
  try_compile(
    NEUTECS_REFLECTION_CHECK
    "${CMAKE_CURRENT_BINARY_DIR}/neutecs_reflection_check"
    "${NEUTECS_REFLECTION_CHECK_SOURCE_DIR}"
    neutecs_reflection_check
    CMAKE_FLAGS "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
    OUTPUT_VARIABLE NEUTECS_REFLECTION_CHECK_OUTPUT)
  if(NEUTECS_REFLECTION_CHECK)
    set(NEUTECS_REFLECTION_FLAGS
        "${NEUTECS_REFLECTION_OPTION};-include;${NEUTECS_REFLECTION_PREINCLUDE}")
  endif()
endif()

if(NEUTECS_REFLECTION_FLAGS)
  set(NEUTECS_REFLECTION_SUPPORTED ON)
else()
  set(NEUTECS_REFLECTION_SUPPORTED OFF)
endif()

# project source

add_library(neutecs INTERFACE)
add_library(atom::neutecs ALIAS neutecs)

if(NEUTECS_SINGLE_HEADER)
  set(NEUTECS_BUILD_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/single_header/include)
else()
  set(NEUTECS_BUILD_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)
endif()

target_include_directories(
  neutecs INTERFACE $<BUILD_INTERFACE:${NEUTECS_BUILD_INCLUDE_DIR}>
                  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

set_target_properties(
  neutecs
  PROPERTIES EXPORT_NAME "neutecs"
             LINKER_LANGUAGE CXX)

if(MINGW AND CMAKE_CXX_COMPILER_ID MATCHES GNU)
  target_link_libraries(neutecs INTERFACE stdc++exp)
elseif(MSVC)
  # /Zc:preprocessor: the reflection macros need the conforming preprocessor
  target_compile_options(neutecs INTERFACE /permissive- /Zc:__cplusplus /Zc:preprocessor)
endif()

include(export_inc)
set(NEUTECS_INC_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include/neutecs)
function(export_as_inc folder)
  export_inc(${NEUTECS_INC_DIR}/detail/${folder} ${NEUTECS_INC_DIR}/${folder}.hpp hpp PUBLIC)
endfunction()
function(export_internal_inc folder)
  export_inc(${NEUTECS_INC_DIR}/detail/${folder} ${NEUTECS_INC_DIR}/detail/${folder}.hpp hpp PUBLIC)
endfunction()
export_as_inc(algorithm)
export_as_inc(concepts)
export_internal_inc(ecs/compile-time/descriptions/add_systems)
export_internal_inc(ecs/compile-time/descriptions/execute)
export_internal_inc(ecs/compile-time/descriptions/enable_features)
export_internal_inc(ecs/compile-time/descriptions)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/compile-time ${NEUTECS_INC_DIR}/detail/ecs/compile-time.hpp hpp)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/concepts ${NEUTECS_INC_DIR}/detail/ecs/concepts.hpp hpp)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/core ${NEUTECS_INC_DIR}/detail/ecs/core.hpp hpp)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/params ${NEUTECS_INC_DIR}/detail/ecs/params.hpp hpp)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/runtime ${NEUTECS_INC_DIR}/detail/ecs/runtime.hpp hpp)
export_inc(${NEUTECS_INC_DIR}/detail/ecs/utility ${NEUTECS_INC_DIR}/detail/ecs/utility.hpp hpp)
export_as_inc(ecs)
export_as_inc(execution)
export_as_inc(execution_resource)
export_as_inc(fstream)
export_as_inc(functional)
export_as_inc(interprocess)
export_as_inc(iterator)
export_as_inc(lockfree)
export_as_inc(memory)
export_as_inc(metafn)
export_as_inc(parallel)
export_as_inc(polymorphic)
export_inc(${NEUTECS_INC_DIR}/detail/ranges/views ${NEUTECS_INC_DIR}/detail/ranges/views.hpp hpp)
export_as_inc(ranges)
export_as_inc(string)
export_as_inc(tuple)
export_as_inc(type_traits)
export_as_inc(utility)

# options support

if(NEUTECS_INCLUDE_HEADERS)
  file(GLIB_RECURSE NEUTECS_SRC_FILES ${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp)
  foreach(src_file ${NEUTECS_SRC_FILES})
    target_sources(neutecs INTERFACE $<BUILD_INTERFACE:${src_file}>)
  endforeach()
endif()

if(NEUTECS_BUILD_DOCS)
  set(DOXY_SOURCE_DIRECTORY ${NEUTECS_SOURCE_DIR}/include)
  set(DOXY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/docs)
  set(DOXY_CSS_DIRECTORY ${doxygen-awesome-css_INCLUDE_DIR})

  configure_file(doxy.in doxy.cfg @ONLY)

  add_custom_target(
    documents
    COMMAND ${DOXYGEN_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/doxy.cfg
    WORKING_DIRECTORY ${NEUTECS_SOURCE_DIR}
    VERBATIM)
endif()

set(NEUTECS_SINGLE_HEADER_INPUT
    "${CMAKE_CURRENT_SOURCE_DIR}/single_header/neutecs.hpp.in")
file(GLOB NEUTECS_PUBLIC_HEADERS
     RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include" CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/include/neutecs/*.hpp")
list(SORT NEUTECS_PUBLIC_HEADERS)
# Macros are needed before the public wrappers in the amalgamated file.
list(REMOVE_ITEM NEUTECS_PUBLIC_HEADERS "neutecs/macros.hpp")

string(CONCAT NEUTECS_SINGLE_HEADER_CONTENT
  "// Generated by CMake from include/neutecs/*.hpp. Do not edit.\n"
  "#pragma once\n\n"
  "#include \"neutecs/macros.hpp\"\n")
foreach(header IN LISTS NEUTECS_PUBLIC_HEADERS)
  string(APPEND NEUTECS_SINGLE_HEADER_CONTENT
         "#include \"${header}\"\n")
endforeach()

set(NEUTECS_SINGLE_HEADER_CONTENT_OLD "")
if(EXISTS "${NEUTECS_SINGLE_HEADER_INPUT}")
  file(READ "${NEUTECS_SINGLE_HEADER_INPUT}"
       NEUTECS_SINGLE_HEADER_CONTENT_OLD)
endif()
if(NOT NEUTECS_SINGLE_HEADER_CONTENT_OLD STREQUAL
   "${NEUTECS_SINGLE_HEADER_CONTENT}")
  file(WRITE "${NEUTECS_SINGLE_HEADER_INPUT}"
       "${NEUTECS_SINGLE_HEADER_CONTENT}")
endif()

find_package(Python3 COMPONENTS Interpreter REQUIRED)
execute_process(
  COMMAND
    "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/amalgamate.py"
    --config "${CMAKE_CURRENT_SOURCE_DIR}/single_header/config.json"
    --source "${CMAKE_CURRENT_SOURCE_DIR}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  COMMAND_ERROR_IS_FATAL ANY)

if(NEUTECS_BUILD_MODULE)
  if((CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND
      CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15) OR
     (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND
      CMAKE_CXX_COMPILER_VERSION VERSION_LESS 18.1.2))
    message(FATAL_ERROR
      "NEUTECS_BUILD_MODULE requires GCC 15+ or Clang 18.1.2+, which ship the "
      "`std` module, but the compiler is "
      "'${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}'.")
  endif()
  include(neutecs_module)
  neutecs_add_std_module(neutecs_std_module)
endif()

if(NEUTECS_USES_STDEXEC)
  set(STDEXEC_BUILD_EXAMPLES OFF)
  include(FetchContent)
  FetchContent_Declare(
    stdexec
    GIT_REPOSITORY https://github.com/NVIDIA/stdexec.git
    GIT_TAG main
    GIT_SHALLOW 1
  )
  FetchContent_MakeAvailable(stdexec)
  target_link_libraries(neutecs INTERFACE STDEXEC::stdexec)
  if(NEUTECS_BUILD_MODULE)
    # stdexec's own module option requires C++23, so its module interface is
    # built here on top of neutecs's `std` module instead.
    add_library(neutecs_stdexec_module STATIC)
    target_sources(
      neutecs_stdexec_module
      PUBLIC FILE_SET CXX_MODULES
             BASE_DIRS ${stdexec_SOURCE_DIR}/modules
             FILES ${stdexec_SOURCE_DIR}/modules/stdexec.cppm)
    # Also turns the stdexec headers of the consumers into `import stdexec;`.
    target_compile_definitions(neutecs_stdexec_module
                               PUBLIC STDEXEC_BUILD_MODULES)
    target_link_libraries(neutecs_stdexec_module PUBLIC STDEXEC::stdexec
                                                        neutecs_std_module)
    set_target_properties(neutecs_stdexec_module
                          PROPERTIES CXX_SCAN_FOR_MODULES ON)
    set(NEUTECS_EXECUTION_MODULE neutecs_stdexec_module)
  endif()
elseif(NEUTECS_USES_BEMAN_EXECUTION)
  if(CMAKE_CXX_STANDARD LESS 23)
    message(FATAL_ERROR
      "NEUTECS_USES_BEMAN_EXECUTION requires C++23 or later, but "
      "CMAKE_CXX_STANDARD is '${CMAKE_CXX_STANDARD}'. ")
  endif()
  include(FetchContent)
  if(NEUTECS_BUILD_MODULE)
    # Build beman's modules with `import std;`, but skip its detection of
    # CMake's `import std` support: neutecs provides the `std` module itself.
    set(BEMAN_USE_MODULES ON)
    set(BEMAN_USE_STD_MODULE OFF)
    set(BEMAN_HAS_IMPORT_STD ON)
  else()
    set(BEMAN_USE_MODULES OFF)
  endif()
  FetchContent_Declare(
    beman_execution
    GIT_REPOSITORY https://github.com/bemanproject/execution.git
    GIT_TAG main
    GIT_SHALLOW 1
  )
  FetchContent_MakeAvailable(beman_execution)
  target_link_libraries(neutecs INTERFACE beman::execution_headers)
  if(NEUTECS_BUILD_MODULE)
    # beman hides its symbols, unlike the headers that neutecs otherwise uses,
    # which makes GCC warn about neutecs types holding beman ones.
    set_target_properties(
      beman.execution
      PROPERTIES CXX_MODULE_STD OFF
                 CXX_VISIBILITY_PRESET default
                 VISIBILITY_INLINES_HIDDEN OFF)
    # Build tree only, beman installs its targets.
    target_link_libraries(beman.execution
                          PUBLIC $<BUILD_INTERFACE:neutecs_std_module>)
    set(NEUTECS_EXECUTION_MODULE beman.execution)
  endif()
endif()

if(NEUTECS_BUILD_MODULE)
  # Every public header, included by the module interface unit.
  set(NEUTECS_MODULE_INC_DIR ${CMAKE_CURRENT_BINARY_DIR}/neutecs_module)
  export_inc(${NEUTECS_INC_DIR} ${NEUTECS_MODULE_INC_DIR}/neutecs_all.hpp hpp
             EXCLUDE ${NEUTECS_INC_DIR}/macros.hpp)

  add_library(neutecs_module STATIC)
  add_library(atom::neutecs_module ALIAS neutecs_module)
  target_include_directories(neutecs_module PRIVATE ${NEUTECS_MODULE_INC_DIR})
  target_sources(
    neutecs_module
    PUBLIC FILE_SET CXX_MODULES
           BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/modules
           FILES ${CMAKE_CURRENT_SOURCE_DIR}/modules/neutecs.cppm)
  target_link_libraries(neutecs_module PUBLIC neutecs neutecs_std_module
                                              ${NEUTECS_EXECUTION_MODULE})
  # The headers of neutecs become `import neutecs;` in the consumers.
  target_compile_definitions(neutecs_module PUBLIC ATOM_USES_MODULES=1)
  set_target_properties(
    neutecs_module
    PROPERTIES EXPORT_NAME "neutecs_module"
               CXX_SCAN_FOR_MODULES ON)
endif()

if(PROJECT_IS_TOP_LEVEL AND NOT DEFINED CMAKE_LINKER_TYPE AND
   NOT "${CMAKE_CXX_FLAGS} ${CMAKE_EXE_LINKER_FLAGS}" MATCHES "(-fuse-ld=|--ld-path=)")
  include(auto_lld)
endif()

include(exec)

if(BUILD_NEUTECS_TESTING)
  enable_testing()
  option(ATOM_TEST_SEE_ALL_TEMPLATE_BACKTRACE OFF)
  set(tests_dir ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  if(NEUTECS_BUILD_MODULE)
    # The tests import neutecs and std. These ones check internals, which the
    # module does not export, so they are implementation units of neutecs.
    set(internal_tests
        utility/constexpr.cpp
        ecs/compile-time/command_pool.cpp
        ecs/compile-time/conflict.cpp
        ecs/compile-time/query_cache.cpp
        ecs/core/slice.cpp
        ecs/core/world_base.cpp
        ecs/params/construct/local.cpp
        ecs/core/command_block_pool.cpp
        ecs/runtime/run_env.cpp
        ecs/runtime/runtime.cpp
        ecs/runtime/stage_sender.cpp
        ecs/runtime/timer.cpp
        ecs/utility/anchor.cpp
        fstream/file_map.cpp
        fstream/file_window.cpp
        fstream/fmbuf.cpp
        fstream/fmstream.cpp
        fstream/ifmstream.cpp
        fstream/ofmstream.cpp
        iterator/iter_wrapper.cpp
        lockfree/inplace_mpmc_queue.cpp
        lockfree/inplace_mpsc_queue.cpp
        lockfree/inplace_spsc_queue.cpp
        lockfree/intrusive_mpsc_queue.cpp
        lockfree/node.cpp
        utility/mask.cpp
        memory/freeable_bytes.cpp
        memory/object_pool.cpp
        ranges/adaptor_closure.cpp
        ranges/concepts.cpp
        reflection/hash.cpp
        reflection/hash_fn.cpp
        reflection/hash_t.cpp
        reflection/offset_helper.cpp
        utility/compressed_element.cpp
        utility/get.cpp
        utility/pipeline.cpp)
    neutecs_test_suite(${tests_dir} ${CMAKE_CURRENT_BINARY_DIR} neutecs_module ${internal_tests})
    exec_fail_dir(${tests_dir}/fail "tests.fail." MODULES LIBS neutecs_module)
  else()
    neutecs_test_suite(${tests_dir} ${CMAKE_CURRENT_BINARY_DIR} neutecs)
    exec_fail_dir(${tests_dir}/fail "tests.fail." LIBS neutecs)
  endif()
  if(ATOM_TEST_SEE_ALL_TEMPLATE_BACKTRACE)
    target_compile_options(neutecs_tests PRIVATE -ftemplate-backtrace-limit=0)
  endif()
  add_executable(neutecs_tests.reflection.name_of-cxx20 ${tests_dir}/ver/reflection/name_of.cpp)
  target_link_libraries(neutecs_tests.reflection.name_of-cxx20 PRIVATE neutecs)
  set_target_properties(
    neutecs_tests.reflection.name_of-cxx20
    PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  if(NEUTECS_REFLECTION_SUPPORTED)
    add_executable(neutecs_tests.reflection.name_of-cxx26
                   ${tests_dir}/ver/reflection/name_of.cpp)
    target_link_libraries(neutecs_tests.reflection.name_of-cxx26 PRIVATE neutecs)
    set_target_properties(
      neutecs_tests.reflection.name_of-cxx26
      PROPERTIES CXX_STANDARD 26 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_compile_options(neutecs_tests.reflection.name_of-cxx26
                           PRIVATE ${NEUTECS_REFLECTION_FLAGS})

    add_custom_target(neutecs_tests.reflection.name_of.compare
      COMMAND ${CMAKE_COMMAND}
        -DCXX20=$<TARGET_FILE:neutecs_tests.reflection.name_of-cxx20>
        -DCXX26=$<TARGET_FILE:neutecs_tests.reflection.name_of-cxx26>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/compare_reflection_name_of.cmake
      DEPENDS neutecs_tests.reflection.name_of-cxx20
              neutecs_tests.reflection.name_of-cxx26
      USES_TERMINAL)
  endif()

  option(BUILD_NEUTECS_SIMDJSON_COMPAT OFF)
  if (BUILD_NEUTECS_SIMDJSON_COMPAT)
    FetchContent_Declare(
      simdjson
      GIT_REPOSITORY https://github.com/simdjson/simdjson.git
      GIT_TAG master
      GIT_SHALLOW 1
    )
    FetchContent_MakeAvailable(simdjson)
    target_link_libraries(neutecs_tests PRIVATE simdjson)
  endif()
endif()

if(BUILD_NEUTECS_EXAMPLES)
  # Examples are registered as tests too, so ctest checks that they still run.
  exec_dir(${CMAKE_CURRENT_SOURCE_DIR}/examples "examples."
           ${CMAKE_CURRENT_BINARY_DIR} true false neutecs)
endif()

if(BUILD_NEUTECS_BENCHMARK)
  set(BENCHMARK_ENABLE_TESTING OFF)
  set(BENCHMARK_INSTALL_DOCS OFF)
  set(BENCHMARK_INSTALL_TOOLS OFF)
  set(INSTALL_GTEST OFF)
  include(FetchContent)
  # set(FETCHCONTENT_FULLY_DISCONNECTED ON)
  FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG main
    GIT_SHALLOW 1)
  set(BENCHMARK_DOWNLOAD_DEPENDENCIES ON)
  FetchContent_MakeAvailable(googlebenchmark)
  set(benchmark_dir ${CMAKE_CURRENT_SOURCE_DIR}/benchmark)
  set(benchmark_output_dir ${CMAKE_CURRENT_BINARY_DIR}/benchmark)
  exec_standard_dir(${benchmark_dir} "bm-" ${benchmark_output_dir} false neutecs benchmark::benchmark)
endif()
