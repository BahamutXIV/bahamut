find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME build_tool COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/build_tool_tests.py)
    set_tests_properties(build_tool PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(NAME dbtool COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/dbtool_tests.py)
    set_tests_properties(dbtool PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(NAME native_test_db COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/native_test_db_tests.py)
    set_tests_properties(native_test_db PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(NAME parallel_tests COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/parallel_tests_tests.py)
    set_tests_properties(parallel_tests PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(NAME docker_artifact COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/docker_artifact_tests.py)
    set_tests_properties(docker_artifact PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME spawn_population
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/spawn_population_tests.py
    )
    set_tests_properties(spawn_population PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME shop_catalog
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/shop_catalog_tests.py
    )
    set_tests_properties(shop_catalog PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME leaf_metadata
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/leaf_metadata_tests.py
    )
    set_tests_properties(leaf_metadata PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME spell_magnitude
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/spell_magnitude_tests.py
    )
    set_tests_properties(spell_magnitude PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME weaponskill_potency
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/weaponskill_potency_tests.py
    )
    set_tests_properties(weaponskill_potency PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME combat_action_gap
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/combat_action_gap_tests.py
    )
    set_tests_properties(combat_action_gap PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME zone_seed
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/zones_seed_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(zone_seed PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME zone_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/zone_enum_tests.py ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME catalog_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/catalog_enum_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(catalog_enum PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME shared_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/shared_enum_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(shared_enum PROPERTIES WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

    add_test(
        NAME aetheryte_topology
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/aetheryte_topology_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(aetheryte_topology PROPERTIES WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

    add_test(
        NAME codegen_engine
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/codegen_engine_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(codegen_engine PROPERTIES WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

    add_test(
        NAME combat_parameters
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/combat_parameters_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(combat_parameters PROPERTIES WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

    add_test(
        NAME gathering_fishing_catalog
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gathering_fishing_catalog_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(gathering_fishing_catalog PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME lua_binding_inventory
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/lua_binding_inventory_tests.py
    )
    set_tests_properties(lua_binding_inventory PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME item_compatibility
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/item_compatibility_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(item_compatibility PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME module_content
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/module_content_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(module_content PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME character_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/character_enum_tests.py
    )
    set_tests_properties(character_enum PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME guildleve_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/guildleve_enum_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(guildleve_enum PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME quest_enum
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/quest_enum_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(quest_enum PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME content_lookup
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/content_lookup_tests.py ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(content_lookup PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )
    set_tests_properties(zone_enum PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
    )

    add_test(
        NAME mariadb_seed
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mariadb_seed_tests.py
    )
    set_tests_properties(mariadb_seed PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        LABELS needs-db
    )

    foreach(headlessSuite crypto packets settings auth lobby world client)
        add_test(
            NAME headless_client_${headlessSuite}
            COMMAND ${Python3_EXECUTABLE} -m tools.headless_client.tests.${headlessSuite}_tests
        )
        set_tests_properties(headless_client_${headlessSuite} PROPERTIES
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        )
    endforeach()

endif()
