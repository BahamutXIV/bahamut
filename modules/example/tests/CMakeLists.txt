# Configured only while "example" is listed in the module manifest.
add_executable(example_module_content_tests example_module_content_tests.cpp)
target_include_directories(example_module_content_tests
    PRIVATE
        ${CMAKE_SOURCE_DIR}/src/common
        ${CMAKE_BINARY_DIR}/generated
)
add_dependencies(example_module_content_tests bahamut_generated_module_content)
add_test(NAME example_module_content COMMAND example_module_content_tests)
