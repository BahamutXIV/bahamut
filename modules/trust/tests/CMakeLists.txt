# Configured only while "trust" is listed in the module manifest.
add_executable(trust_rules_tests trust_rules_tests.cpp)
target_link_libraries(trust_rules_tests PRIVATE LuaJIT::LuaJIT)
# bahamut_common copies the LuaJIT runtime library next to the test binaries.
add_dependencies(trust_rules_tests bahamut_common)
add_test(
    NAME trust_rules
    COMMAND trust_rules_tests
        "${CMAKE_SOURCE_DIR}/modules/trust"
        "${CMAKE_CURRENT_SOURCE_DIR}/trust_rules_tests.lua")
