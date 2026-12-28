add_library(bahamut_map_core STATIC
    command/command_acquisition.cpp
    command/action_metadata.cpp
    command/action_owner.cpp
    command/parley_actions.cpp
    battle/battle_action_reader.cpp
    ability.cpp
    spell.cpp
    weapon_skill.cpp
    mobskill.cpp
    gathering/gathering_actions.cpp
    gathering/node_selection.cpp
    crafting/synthesis_actions.cpp
    crafting/synthesis_session.cpp
    crafting/synthesis_persistence.cpp
    crafting/synthesis_formulas.cpp
    crafting/recipe_support.cpp
    crafting/crafting_facility.cpp
    mob/mob_parts.cpp
    mob/monster_speeds.cpp
    mob/mob_transitions.cpp
    data/loader.cpp
    data/open_world_coffers.cpp
    data/datasets/fishing/dataset.cpp
    data/datasets/gathering/dataset.cpp
    data/datasets/guildleves/dataset.cpp
    data/datasets/mob_pools/dataset.cpp
    data/datasets/zones/mobs/dataset.cpp
    content_module_loader.cpp
    cpp_module.cpp
    gm_command_parser.cpp
    gm_command_registry.cpp
    client_send_assembly.cpp
    ipc_client.cpp
    map_diagnostics.cpp
    map_engine.cpp
    map_static_data.cpp
    map_packet_processor.cpp
    map_runtime.cpp
    map_runtime_actor_lifecycle.cpp
    map_runtime_actor_presentation.cpp
    map_runtime_actor_streaming.cpp
    map_runtime_airship.cpp
    map_runtime_armoire.cpp
    map_runtime_battle.cpp
    map_runtime_bazaar.cpp
    map_runtime_trust_brain.cpp
    map_runtime_trust_encounter.cpp
    map_runtime_trust_formation.cpp
    map_runtime_trust_walker.cpp
    map_runtime_trusts.cpp
    map_runtime_behest.cpp
    map_runtime_caravan.cpp
    map_runtime_character.cpp
    map_runtime_claim.cpp
    map_runtime_coffers.cpp
    map_runtime_confirmation.cpp
    map_runtime_content.cpp
    map_runtime_content_actors.cpp
    map_runtime_crafting.cpp
    map_runtime_environment.cpp
    map_runtime_event.cpp
    map_runtime_event_conditions.cpp
    map_runtime_facades.cpp
    map_runtime_ferry.cpp
    map_runtime_doors.cpp
    approach_doors.cpp
    map_runtime_gathering.cpp
    map_runtime_groups.cpp
    map_runtime_guildleves.cpp
    map_runtime_inventory.cpp
    map_runtime_item_search.cpp
    map_runtime_item_use.cpp
    map_runtime_loot.cpp
    map_runtime_loot_list.cpp
    map_runtime_materia.cpp
    map_runtime_messages.cpp
    map_runtime_ally.cpp
    map_runtime_mob_casting.cpp
    map_runtime_mob_combat.cpp
    map_runtime_mob_population.cpp
    map_runtime_mounts.cpp
    map_runtime_movement.cpp
    map_runtime_party_loot.cpp
    map_runtime_progression.cpp
    map_runtime_quest.cpp
    map_runtime_raid_lockout.cpp
    map_runtime_repair.cpp
    map_runtime_resources.cpp
    map_runtime_results.cpp
    map_runtime_retainers.cpp
    map_runtime_search.cpp
    map_runtime_skirmish.cpp
    map_runtime_social.cpp
    map_runtime_status.cpp
    map_runtime_trade.cpp
    map_runtime_transport.cpp
    map_runtime_variables.cpp
    map_runtime_visibility.cpp
    map_settings.cpp
    parameter_data.cpp
    player_title_selection.cpp
    grand_company.cpp
    faction_credits.cpp
    guildleve_journal.cpp
    quest_journal.cpp
    quest_progression.cpp
    guildleve_schedule.cpp
    retainer_meeting.cpp
    retainer_roster.cpp
    service_init.cpp
    session_lifecycle.cpp
    spawn_handler.cpp
)

if(MSVC)
    set_source_files_properties(map_runtime.cpp PROPERTIES COMPILE_OPTIONS "/bigobj")
endif()

target_include_directories(bahamut_map_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bahamut_map_core
    PUBLIC
        bahamut_common
)

bahamut_precompile_headers(bahamut_map_core)

add_subdirectory(actor)
add_subdirectory(ai)
add_subdirectory(battle)
add_subdirectory(content)
add_subdirectory(director)
add_subdirectory(environment)
add_subdirectory(inventory)
add_subdirectory(lua)
add_subdirectory(mob)
add_subdirectory(navigation)
add_subdirectory(session)
add_subdirectory(transports)
add_subdirectory(zone)
add_subdirectory(utils)

add_executable(bahamut_map
    main.cpp
)

target_link_libraries(bahamut_map
    PRIVATE
        bahamut_map_core
)

# Compiled-in C++ content modules: each modules/<name>/ folder listed in
# modules/init.txt, then modules/init.local.txt (the same list the Lua loader
# and dbtool read), contributes its .cpp files straight onto the bahamut_map
# executable, never onto bahamut_map_core, so tests and other core consumers
# never link operator modules. Modules with no .cpp files (Lua/SQL-only)
# contribute nothing.
bahamut_read_module_manifest(bahamutMapModuleNames)

foreach(bahamutMapModuleName IN LISTS bahamutMapModuleNames)
    set(bahamutMapModuleDir "${CMAKE_SOURCE_DIR}/modules/${bahamutMapModuleName}")
    if(NOT IS_DIRECTORY "${bahamutMapModuleDir}")
        message(WARNING "module '${bahamutMapModuleName}' is listed in modules/init.txt or init.local.txt but has no folder")
        continue()
    endif()

    # A module's tests/ folder builds its own target and never links into the
    # service. The glob is relative so a checkout path cannot act as a regex.
    file(GLOB_RECURSE bahamutMapModuleSources CONFIGURE_DEPENDS
        RELATIVE "${bahamutMapModuleDir}" "${bahamutMapModuleDir}/*.cpp")
    list(FILTER bahamutMapModuleSources EXCLUDE REGEX "^tests/")
    list(TRANSFORM bahamutMapModuleSources PREPEND "${bahamutMapModuleDir}/")
    if(bahamutMapModuleSources)
        target_sources(bahamut_map PRIVATE ${bahamutMapModuleSources})
        target_include_directories(bahamut_map PRIVATE "${bahamutMapModuleDir}")
    endif()
endforeach()
