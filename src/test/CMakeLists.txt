CPMAddPackage(
    NAME Catch2
    GITHUB_REPOSITORY catchorg/Catch2
    GIT_TAG v3.7.1
    SYSTEM ON
    OPTIONS
        "CATCH_INSTALL_DOCS OFF"
        "CATCH_INSTALL_EXTRAS OFF"
)

add_library(bahamut_fake_database INTERFACE)
target_include_directories(bahamut_fake_database
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
)

add_library(bahamut_tcp_test_client STATIC
    tests/common/net/tcp_test_client.cpp
)
target_link_libraries(bahamut_tcp_test_client PUBLIC bahamut_common)

add_library(bahamut_test_harness STATIC
    tests/harness/test_char.cpp
    tests/harness/world_linkshell_harness.cpp
    tests/harness/event_packet_harness.cpp
    tests/harness/temp_directory.cpp
    tests/harness/lua_content_behavior_harness.cpp
)
target_include_directories(bahamut_test_harness
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
)
target_link_libraries(bahamut_test_harness
    PUBLIC
        bahamut_world_core
        bahamut_map_core
)

# OBJECT, not STATIC: a static library would drop the self-registering cases in
# cli_tests.cpp. test_runner.cpp and test_lua_bindings.cpp include each other's
# headers, so the Lua bindings stay with the executable.
add_library(bahamut_test_framework OBJECT
    framework/test_case.cpp
    framework/test_suite.cpp
    framework/test_matcher.cpp
    framework/test_collector.cpp
    framework/test_runner.cpp
    framework/test_settings.cpp
    framework/cli_tests.cpp
    framework/reporters/console_reporter.cpp
    framework/reporters/ctrf_reporter.cpp
    framework/reporters/reporter_container.cpp
)
target_include_directories(bahamut_test_framework
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
    PRIVATE
        ${CMAKE_SOURCE_DIR}/src
)
target_compile_definitions(bahamut_test_framework PRIVATE CATCH_CONFIG_NO_COUNTER)
if(MSVC)
    target_compile_options(bahamut_test_framework PRIVATE /bigobj)
endif()
target_link_libraries(bahamut_test_framework
    PUBLIC
        bahamut_common
        bahamut_test_harness
        Catch2::Catch2
)
bahamut_precompile_headers(bahamut_test_framework <catch2/catch_test_macros.hpp>)

add_executable(bahamut_test
    main.cpp
    tests/harness/test_application.cpp
    tests/harness/test_player.cpp
    tests/harness/test_lua_bindings.cpp
)

target_include_directories(bahamut_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(bahamut_test PRIVATE CATCH_CONFIG_NO_COUNTER)

if(MSVC)
    # The sol2 usertype registration table has grown past the default COFF
    # section limit.
    set_source_files_properties(tests/harness/test_lua_bindings.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()

target_link_libraries(bahamut_test
    PRIVATE
        bahamut_common
        bahamut_test_framework
        bahamut_test_harness
        Catch2::Catch2
)

bahamut_precompile_headers(bahamut_test <catch2/catch_test_macros.hpp>)

add_test(NAME bahamut_test COMMAND bahamut_test --keep-going)
set_tests_properties(bahamut_test PROPERTIES
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    LABELS needs-db
)

# Pure-logic cases that need no database, map, world or harness. It compiles the
# two production sources its cases exercise instead of linking their libraries,
# and uses Catch2's own main, so nothing starts a database or the Lua runner.
add_executable(bahamut_unit_test
    tests/common/env_tests.cpp
    tests/map/environment/eorzea_time_tests.cpp
    ${CMAKE_SOURCE_DIR}/src/common/env.cpp
    ${CMAKE_SOURCE_DIR}/src/map/environment/eorzea_time.cpp
)
target_include_directories(bahamut_unit_test
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tests
        ${CMAKE_SOURCE_DIR}/src/common
        ${CMAKE_SOURCE_DIR}/src/map
)
target_compile_definitions(bahamut_unit_test PRIVATE CATCH_CONFIG_NO_COUNTER)
target_link_libraries(bahamut_unit_test PRIVATE Catch2::Catch2WithMain)

add_test(NAME bahamut_unit_test COMMAND bahamut_unit_test)
set_tests_properties(bahamut_unit_test PROPERTIES
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
)

add_subdirectory(tests)
add_subdirectory(python)

# Manual disposable-child acceptance; excluded from normal builds and CTest.
if(WIN32)
    add_executable(bahamut_party_loot_process_loss EXCLUDE_FROM_ALL manual/party_loot_process_loss.cpp)
    target_link_libraries(bahamut_party_loot_process_loss PRIVATE bahamut_common bahamut_test_harness)
    if(MSVC)
        target_compile_options(bahamut_party_loot_process_loss PRIVATE /bigobj)
    endif()
endif()

# A listed module registers its own tests in modules/<name>/tests/CMakeLists.txt.
bahamut_read_module_manifest(bahamutTestModuleNames)
foreach(bahamutTestModuleName IN LISTS bahamutTestModuleNames)
    set(bahamutTestModuleTestsDir "${CMAKE_SOURCE_DIR}/modules/${bahamutTestModuleName}/tests")
    if(EXISTS "${bahamutTestModuleTestsDir}/CMakeLists.txt")
        add_subdirectory("${bahamutTestModuleTestsDir}" "${CMAKE_BINARY_DIR}/module-tests/${bahamutTestModuleName}")
    endif()
endforeach()
