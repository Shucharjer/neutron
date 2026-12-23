function(exec_standard_dir dir prefix output_dir as_test)
  set(libs ${ARGN})

  file(GLOB_RECURSE source RELATIVE ${dir}/src ${dir}/src/*.cpp)
  foreach(src_file ${source})
    string(REPLACE ".cpp" "" exec_base ${src_file})
    string(REPLACE "/" "." exec_name ${exec_base})
    set(exec_name ${prefix}${exec_name})
    add_executable(${exec_name} ${dir}/src/${src_file})
    target_include_directories(${exec_name} PRIVATE $<BUILD_INTERFACE:${dir}/include>)
    target_link_libraries(${exec_name} PRIVATE ${libs})
    set_target_properties(${exec_name} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY ${output_dir}
    )
    if(as_test)
      add_test(NAME ${exec_name} COMMAND $<TARGET_FILE:${exec_name}>)
      set_tests_properties(${exec_name} PROPERTIES TIMEOUT 30)
    endif()
  endforeach()
endfunction()

function(exec_dir dir prefix output_dir as_test strip_output)
  set(libs ${ARGN})

  file(GLOB_RECURSE source RELATIVE ${dir} ${dir}/*.cpp)
  foreach(src_file ${source})
    string(REPLACE ".cpp" "" exec_base ${src_file})
    string(REPLACE "/" "." exec_name ${exec_base})
    set(exec_name ${prefix}${exec_name})
    add_executable(${exec_name} ${dir}/${src_file})
    target_link_libraries(${exec_name} PRIVATE ${libs})
    set_target_properties(${exec_name} PROPERTIES
      RUNTIME_OUTPUT_DIRECTORY ${output_dir}
    )
    if(as_test)
      add_test(NAME ${exec_name} COMMAND $<TARGET_FILE:${exec_name}>)
      set_tests_properties(${exec_name} PROPERTIES TIMEOUT 30)
    endif()
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND ${strip_output})
      add_custom_command(TARGET ${exec_name}
        COMMAND ${CMAKE_STRIP} $<TARGET_FILE:${exec_name}>
        COMMENT "Shrink executable size by stripping debug symbols"
      )
    endif()
  endforeach()
endfunction()

function(neutron_test_suite dir output_dir library)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS RELATIVE ${dir}/src ${dir}/src/*.cpp)
  list(REMOVE_ITEM sources main.cpp)
  add_executable(neutron_tests ${dir}/src/main.cpp)
  target_link_libraries(neutron_tests PRIVATE ${library})
  target_include_directories(neutron_tests PRIVATE ${dir}/include ${output_dir})
  set_target_properties(neutron_tests PROPERTIES
    CXX_SCAN_FOR_MODULES ${NEUTRON_BUILD_MODULE}
    RUNTIME_OUTPUT_DIRECTORY ${output_dir})

  set(catalog "")
  foreach(src_file IN LISTS sources)
    string(REGEX REPLACE "\\.cpp$" "" name "${src_file}")
    string(MAKE_C_IDENTIFIER "test_${name}" entry)
    string(REPLACE "/" "." name "${name}")
    string(APPEND catalog "TEST_CASE(\"${name}\", ${entry})\n")
    if(NEUTRON_BUILD_MODULE AND src_file IN_LIST ARGN)
      # A source cannot become a module unit conditionally, so it is included
      # by a generated one.
      set(unit_file ${CMAKE_CURRENT_BINARY_DIR}/module_units/${src_file})
      string(CONCAT unit_content
        "// Generated: compiles the source below as an implementation unit.\n"
        "module;\n"
        "// Macros, which modules do not export.\n"
        "#include <cstddef> // offsetof\n"
        "#include \"neutron/detail/utility/macros.hpp\"\n"
        "#if ATOM_HAS_REFLECTION\n"
        "    #include <meta>\n"
        "#else\n"
        "    #include \"neutron/detail/reflection/legacy/user_macros.hpp\"\n"
        "#endif\n"
        "module neutron;\n"
        "import std;\n"
        "#include \"${dir}/src/${src_file}\"\n")
      file(GENERATE OUTPUT ${unit_file} CONTENT "${unit_content}")
      target_sources(neutron_tests PRIVATE ${unit_file})
      set_property(SOURCE ${unit_file} APPEND PROPERTY COMPILE_OPTIONS
                   $<$<CXX_COMPILER_ID:GNU>:-Wno-subobject-linkage>)
    else()
      target_sources(neutron_tests PRIVATE ${dir}/src/${src_file})
    endif()
  endforeach()
  file(GENERATE OUTPUT ${output_dir}/test_cases.inc CONTENT "${catalog}")
  add_test(NAME neutron_tests COMMAND neutron_tests)
  set_tests_properties(neutron_tests PROPERTIES TIMEOUT 180)
endfunction()

# Sources that must not compile. Each one is a target excluded from the
# build, and a test that builds it: the test passes if the build fails with a
# diagnostic matching the regular expression on the first line of the source,
# `// expect: <regex>`. MODULES: the sources import the `neutron` module.
function(exec_fail_dir dir prefix)
  cmake_parse_arguments(ARG "MODULES" "" "LIBS" ${ARGN})

  file(GLOB_RECURSE source RELATIVE ${dir} ${dir}/*.cpp)
  foreach(src_file ${source})
    string(REPLACE ".cpp" "" exec_base ${src_file})
    string(REPLACE "/" "." exec_name ${exec_base})
    set(exec_name ${prefix}${exec_name})
    file(STRINGS ${dir}/${src_file} expect LIMIT_COUNT 1 REGEX "^// expect: ")
    if(NOT expect)
      message(FATAL_ERROR "${dir}/${src_file} lacks a `// expect: ` line")
    endif()
    string(REGEX REPLACE "^// expect: " "" expect "${expect}")

    add_executable(${exec_name} EXCLUDE_FROM_ALL ${dir}/${src_file})
    target_link_libraries(${exec_name} PRIVATE ${ARG_LIBS})
    set_target_properties(${exec_name} PROPERTIES
      CXX_SCAN_FOR_MODULES ${ARG_MODULES}
      EXCLUDE_FROM_DEFAULT_BUILD ON
    )
    add_test(NAME ${exec_name}
      COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR}
              --target ${exec_name} --config $<CONFIG>)
    # Builds of one tree must not run at the same time.
    set_tests_properties(${exec_name} PROPERTIES
      PASS_REGULAR_EXPRESSION "${expect}"
      RESOURCE_LOCK neutron_build_tree
      TIMEOUT 120
    )
  endforeach()
endfunction()
