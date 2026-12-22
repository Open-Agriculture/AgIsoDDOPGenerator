foreach(test_target example_pool_test task_data_import_test)
  add_executable(${test_target} ${test_target}.cpp
                                ${PROJECT_SOURCE_DIR}/src/task_data_import.cpp)
  set_property(TARGET ${test_target} PROPERTY CXX_STANDARD 17)
  set_property(TARGET ${test_target} PROPERTY CXX_STANDARD_REQUIRED true)
  target_include_directories(${test_target}
                             PRIVATE ${PROJECT_SOURCE_DIR}/include)
  target_link_libraries(${test_target} PRIVATE isobus::Isobus isobus::Utility
                                               tinyxml2::tinyxml2)
endforeach()

add_test(NAME example_v3_pool_round_trip
         COMMAND example_pool_test
                 "${PROJECT_SOURCE_DIR}/examples/EXAMPLE.ddop" 3)

add_test(NAME example_v4_pool_round_trip
         COMMAND example_pool_test
                 "${PROJECT_SOURCE_DIR}/examples/EXAMPLE_V4.ddop" 4)

add_test(NAME task_data_import
         COMMAND task_data_import_test
                 "${PROJECT_SOURCE_DIR}/examples/TASKDATA.XML")

add_executable(
  ddop_validator_test ddop_validator_test.cpp
                      "${PROJECT_SOURCE_DIR}/src/ddop_validator.cpp")
set_property(TARGET ddop_validator_test PROPERTY CXX_STANDARD 17)
set_property(TARGET ddop_validator_test PROPERTY CXX_STANDARD_REQUIRED true)
target_include_directories(ddop_validator_test
                           PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(ddop_validator_test PRIVATE isobus::Isobus
                                                  isobus::Utility)

add_test(NAME ddop_validator_rules COMMAND ddop_validator_test)

add_executable(c_export_test c_export_test.cpp
                             "${PROJECT_SOURCE_DIR}/src/c_export.cpp")
set_property(TARGET c_export_test PROPERTY CXX_STANDARD 17)
set_property(TARGET c_export_test PROPERTY CXX_STANDARD_REQUIRED true)
target_include_directories(c_export_test
                           PRIVATE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(c_export_test PRIVATE isobus::Isobus isobus::Utility)

add_test(NAME c_export COMMAND c_export_test)

add_test(NAME c_export_example_v3
         COMMAND c_export_test "${PROJECT_SOURCE_DIR}/examples/EXAMPLE.ddop" 3)

# Export one example DDOP at build time and compile its header as strict C99 and
# as C++, the way firmware would include it
enable_language(C)

set(EXPORTED_HEADER "${CMAKE_CURRENT_BINARY_DIR}/exported/example_ddop.h")
add_custom_command(
  OUTPUT "${EXPORTED_HEADER}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${CMAKE_CURRENT_BINARY_DIR}/exported"
  COMMAND c_export_test "${PROJECT_SOURCE_DIR}/examples/EXAMPLE_V4.ddop" 4
          "${EXPORTED_HEADER}"
  DEPENDS c_export_test "${PROJECT_SOURCE_DIR}/examples/EXAMPLE_V4.ddop"
  COMMENT "Exporting EXAMPLE_V4.ddop as a C header")

add_executable(
  c_export_header_test c_export_header_test.c c_export_header_cpp_test.cpp
                       "${EXPORTED_HEADER}")
set_target_properties(
  c_export_header_test
  PROPERTIES C_STANDARD 99
             C_STANDARD_REQUIRED true
             C_EXTENSIONS false
             CXX_STANDARD 17
             CXX_STANDARD_REQUIRED true)
target_include_directories(c_export_header_test
                           PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/exported")
target_link_libraries(c_export_header_test PRIVATE isobus::Isobus
                                                   isobus::Utility)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(
    c_export_header_test
    PRIVATE "$<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra;-pedantic;-Werror>")
endif()

add_test(NAME c_export_header COMMAND c_export_header_test)
