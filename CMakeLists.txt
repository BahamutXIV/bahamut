cmake_minimum_required(VERSION 3.21)

project(BahamutXIV
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Plain Release otherwise carries no PDBs, so a Release crash report's stack
# section can never symbolize. /Z7 embeds debug info in each object (no
# shared compiler PDB, so parallel cl.exe never race one .pdb and sccache
# can cache the objects); /DEBUG tells the linker to collect it into a PDB;
# /OPT:REF and /OPT:ICF are restated explicitly because /DEBUG alone would
# otherwise fall back to disabling them, undoing Release's dead-code and
# COMDAT folding. Debug's flags are untouched.
if(MSVC)
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /Z7")
    set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} /Z7")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
endif()

# The Visual Studio generator hands all of a project's sources to one cl.exe
# without /MP, so a large target compiles one file at a time. MultiToolTask
# runs one cl.exe per source and caps the total across projects at the MSBuild
# node count, so `cmake --build --parallel N` still bounds compiler processes.
if(CMAKE_GENERATOR MATCHES "^Visual Studio")
    set(CMAKE_VS_GLOBALS
        "UseMultiToolTask=true"
        "EnforceProcessCountAcrossBuilds=true"
        "MultiProcMaxCount=$(MSBuildNodeCount)"
    )
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Directory where runtime DLLs must sit beside executables. Multi-config
# generators (Visual Studio) append the per-config subdirectory to the runtime
# output directory; single-config generators (Ninja) place binaries directly in
# it. Runtime-DLL copy steps target this so both layouts resolve dependencies.
get_property(BAHAMUT_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(BAHAMUT_MULTI_CONFIG)
    set(BAHAMUT_RUNTIME_DLL_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>")
else()
    set(BAHAMUT_RUNTIME_DLL_DIR "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()

list(APPEND CMAKE_MODULE_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/find"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/project"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/settings"
)
include(CPM)

set(BAHAMUT_EXT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ext" CACHE PATH "Bahamut local external dependency root")
set(BAHAMUT_MARIADB_ROOT "${BAHAMUT_EXT_DIR}/mariadb" CACHE PATH "Bahamut local MariaDB Connector/C root")
set(BAHAMUT_LUAJIT_ROOT "${BAHAMUT_EXT_DIR}/luajit" CACHE PATH "Bahamut local LuaJIT root")
set(BAHAMUT_ASIO_ROOT "${BAHAMUT_EXT_DIR}/asio" CACHE PATH "Bahamut local standalone Asio root")
set(BAHAMUT_OPENSSL_ROOT "${BAHAMUT_EXT_DIR}/openssl" CACHE PATH "Bahamut local OpenSSL root")
set(BAHAMUT_FMT_ROOT "${BAHAMUT_EXT_DIR}/fmt" CACHE PATH "Bahamut local fmt root")
set(BAHAMUT_SPDLOG_ROOT "${BAHAMUT_EXT_DIR}/spdlog" CACHE PATH "Bahamut local spdlog root")
set(BAHAMUT_PCG_ROOT "${BAHAMUT_EXT_DIR}/pcg" CACHE PATH "Bahamut local PCG root")
set(BAHAMUT_YAML_ROOT "${BAHAMUT_EXT_DIR}/yaml-cpp" CACHE PATH "Bahamut YAML parser root")

file(GLOB bahamutYamlSources CONFIGURE_DEPENDS "${BAHAMUT_YAML_ROOT}/src/*.cpp")
add_library(bahamut_yaml STATIC ${bahamutYamlSources})
target_include_directories(bahamut_yaml SYSTEM PUBLIC "${BAHAMUT_YAML_ROOT}/include")
target_include_directories(bahamut_yaml PRIVATE "${BAHAMUT_YAML_ROOT}/src")
target_compile_definitions(bahamut_yaml PUBLIC YAML_CPP_STATIC_DEFINE)

set(BAHAMUT_ASIO_INCLUDE_DIR "${BAHAMUT_ASIO_ROOT}/include")
if(NOT EXISTS "${BAHAMUT_ASIO_INCLUDE_DIR}/asio.hpp")
    message(FATAL_ERROR "standalone Asio headers were not found at ${BAHAMUT_ASIO_INCLUDE_DIR}")
endif()

if(NOT EXISTS "${BAHAMUT_FMT_ROOT}/include/fmt/base.h")
    message(FATAL_ERROR "fmt headers were not found at ${BAHAMUT_FMT_ROOT}/include/fmt")
endif()

if(NOT EXISTS "${BAHAMUT_SPDLOG_ROOT}/include/spdlog/spdlog.h")
    message(FATAL_ERROR "spdlog headers were not found at ${BAHAMUT_SPDLOG_ROOT}/include/spdlog")
endif()

if(NOT EXISTS "${BAHAMUT_PCG_ROOT}/include/pcg_random.hpp")
    message(FATAL_ERROR "PCG headers were not found at ${BAHAMUT_PCG_ROOT}/include")
endif()

add_library(bahamut_asio INTERFACE)
target_include_directories(bahamut_asio
    INTERFACE
        "${BAHAMUT_ASIO_INCLUDE_DIR}"
)
target_compile_definitions(bahamut_asio
    INTERFACE
        ASIO_STANDALONE
        ASIO_NO_DEPRECATED
)

if(WIN32)
    target_compile_definitions(bahamut_asio
        INTERFACE
            NOMINMAX
            WIN32_LEAN_AND_MEAN
            _WIN32_WINNT=0x0A00
    )

    target_link_libraries(bahamut_asio
        INTERFACE
            ws2_32
            mswsock
    )
endif()

find_package(MariaDBConnectorC REQUIRED)

find_package(ZeroMQ REQUIRED)

find_package(LuaJIT REQUIRED)

if(NOT EXISTS "${BAHAMUT_EXT_DIR}/sol/include/sol/sol.hpp")
    message(FATAL_ERROR "sol2 headers were not found at ${BAHAMUT_EXT_DIR}/sol/include/sol")
endif()
add_library(sol2::sol2 INTERFACE IMPORTED)
set_target_properties(sol2::sol2 PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${BAHAMUT_EXT_DIR}/sol/include"
)

# Asio, cpp-httplib, and the std::thread sites (auth listener loop, Lua hot-reload
# poller) need an explicit threading library on POSIX toolchains; MSVC links it
# implicitly. Threads::Threads is propagated through bahamut_common to every
# service and test target.
find_package(Threads REQUIRED)

find_package(OpenSSLBahamut REQUIRED)

# Drives the configure-time IPC stub generation below (tools/generate_ipc_stubs.py).
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(BAHAMUT_PYTHON_EXECUTABLE "${Python3_EXECUTABLE}" CACHE FILEPATH
    "Python interpreter selected by CMake" FORCE)

add_subdirectory(ext/argon2)
add_subdirectory(ext/cpp-httplib)

# cpptrace is used only by the Windows crash reporter.
if(WIN32)
    add_subdirectory(ext/cpptrace)
endif()
add_subdirectory(ext/nlohmann)
add_subdirectory(ext/fmt)
add_subdirectory(ext/spdlog)
add_subdirectory(ext/efsw)
add_subdirectory(ext/alpaca)
add_subdirectory(ext/concurrentqueue)
add_subdirectory(ext/recastnavigation)

# First-party warning baseline. Defined after the ext/ subdirectories so vendored
# dependencies never inherit it; link_libraries then applies it to every Bahamut
# target created below (services and tests).
include(BahamutWarnings)
link_libraries(bahamut_warnings)

# Fused multiply-add rounds differently, so arm64 builds would compute different
# damage than x86-64 and MSVC builds.
if(NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()
include(BahamutPrecompiledHeaders)

# Generate the IPC message stubs (MessageType enum, dispatch base) from the
# struct list in tools/generate_ipc_stubs.py before src/common configures,
# since src/common/ipc.h includes the generated header.
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tools/generate_ipc_stubs.py
)
execute_process(
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/generate_ipc_stubs.py ${CMAKE_BINARY_DIR}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    RESULT_VARIABLE BAHAMUT_IPC_STUBS_EXIT_CODE
)
if(NOT BAHAMUT_IPC_STUBS_EXIT_CODE EQUAL 0)
    message(FATAL_ERROR "Failed to generate IPC stubs")
endif()

# Lua enum products are committed and gate-checked. C++ products stay under
# the build tree and refresh only when their generator, source, or pins change.
# A rule's DEPENDS must match what its generator fingerprints: a generator that
# leaves current outputs untouched would otherwise rerun on every build.
function(bahamut_codegen_rule)
    cmake_parse_arguments(PARSE_ARGV 0 rule "" "COMMENT" "OUTPUT;COMMAND;DEPENDS")
    add_custom_command(
        OUTPUT ${rule_OUTPUT}
        COMMAND ${Python3_EXECUTABLE} -m ${rule_COMMAND}
            --root ${CMAKE_SOURCE_DIR} --build-dir ${CMAKE_BINARY_DIR} --cpp-only
        DEPENDS ${rule_DEPENDS}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "${rule_COMMENT}"
        VERBATIM
    )
endfunction()

set(BAHAMUT_BNPC_CLASS_ENUM_STAMP ${CMAKE_BINARY_DIR}/generated/.bnpc_class_codegen.stamp)
set(BAHAMUT_BNPC_CLASS_ENUM_HEADER ${CMAKE_BINARY_DIR}/generated/data/enums/bnpc_class.h)
bahamut_codegen_rule(
    OUTPUT ${BAHAMUT_BNPC_CLASS_ENUM_STAMP} ${BAHAMUT_BNPC_CLASS_ENUM_HEADER}
    COMMAND tools.codegen.build_bnpc_class_table
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/build_bnpc_class_table.py
        ${CMAKE_SOURCE_DIR}/tools/codegen/enum_pins.py
        ${CMAKE_SOURCE_DIR}/data/enums/bnpc_class.yaml
        ${CMAKE_SOURCE_DIR}/sql/actor_class.sql
    COMMENT "Generate pinned BNPC class C++ enum"
)
add_custom_target(
    bahamut_generated_enums
    DEPENDS
        ${BAHAMUT_BNPC_CLASS_ENUM_STAMP} ${BAHAMUT_BNPC_CLASS_ENUM_HEADER}
)

set(BAHAMUT_SHARED_ENUM_STAMPS)
set(BAHAMUT_SHARED_ENUM_HEADERS)
function(bahamut_generate_shared_enum family generator)
    set(stamp ${CMAKE_BINARY_DIR}/generated/.${family}_codegen.stamp)
    set(header ${CMAKE_BINARY_DIR}/generated/data/enums/${family}.h)
    bahamut_codegen_rule(
        OUTPUT ${stamp} ${header}
        COMMAND tools.codegen.${generator}
        DEPENDS
            ${CMAKE_SOURCE_DIR}/tools/codegen/${generator}.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/cpp_enum.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/common.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/enum_pins.py
            ${ARGN}
        COMMENT "Generate shared ${family} IDs"
    )
    set(BAHAMUT_SHARED_ENUM_STAMPS ${BAHAMUT_SHARED_ENUM_STAMPS} ${stamp} PARENT_SCOPE)
    set(BAHAMUT_SHARED_ENUM_HEADERS ${BAHAMUT_SHARED_ENUM_HEADERS} ${header} PARENT_SCOPE)
endfunction()
bahamut_generate_shared_enum(status_effect build_status_effect_tables
    ${CMAKE_SOURCE_DIR}/data/status_effects.yaml
    ${CMAKE_SOURCE_DIR}/data/enums/status_effect.yaml
)
bahamut_generate_shared_enum(action build_action_table
    ${CMAKE_SOURCE_DIR}/tools/codegen/build_action_definitions.py
    ${CMAKE_SOURCE_DIR}/sql/actions.sql
    ${CMAKE_SOURCE_DIR}/data/enums/action.yaml
)
# Engine families render through python -m tools.codegen --family; the
# dependencies match engine.native_inputs.
function(bahamut_generate_engine_enum family)
    set(stamp ${CMAKE_BINARY_DIR}/generated/.${family}_codegen.stamp)
    set(header ${CMAKE_BINARY_DIR}/generated/data/enums/${family}.h)
    bahamut_codegen_rule(
        OUTPUT ${stamp} ${header}
        COMMAND tools.codegen --family ${family}
        DEPENDS
            ${CMAKE_SOURCE_DIR}/tools/codegen/engine.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/cpp_enum.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/enum_pins.py
            ${CMAKE_SOURCE_DIR}/tools/codegen/templates/enum.h.j2
            ${CMAKE_SOURCE_DIR}/tools/codegen/templates/constants.h.j2
            ${CMAKE_SOURCE_DIR}/data/schemas/enums/_enum.schema.json
            ${CMAKE_SOURCE_DIR}/data/enums/${family}.yaml
            ${ARGN}
        COMMENT "Generate shared ${family} IDs"
    )
    set(BAHAMUT_SHARED_ENUM_STAMPS ${BAHAMUT_SHARED_ENUM_STAMPS} ${stamp} PARENT_SCOPE)
    set(BAHAMUT_SHARED_ENUM_HEADERS ${BAHAMUT_SHARED_ENUM_HEADERS} ${header} PARENT_SCOPE)
endfunction()
bahamut_generate_engine_enum(command)
bahamut_generate_engine_enum(job_stone)
bahamut_generate_engine_enum(title)
bahamut_generate_engine_enum(initial_town)
bahamut_generate_engine_enum(tribe)
bahamut_generate_engine_enum(modifier)
bahamut_generate_engine_enum(mob_modifier)
bahamut_generate_engine_enum(inv_error)
bahamut_generate_engine_enum(music)
bahamut_generate_engine_enum(grand_company
    ${CMAKE_SOURCE_DIR}/tools/codegen/templates/grand_company.h.j2
)
bahamut_generate_engine_enum(weather
    ${CMAKE_SOURCE_DIR}/tools/codegen/templates/weather.h.j2
    ${CMAKE_SOURCE_DIR}/data/weather.yaml
)
bahamut_generate_shared_enum(class_name build_class_name_table
    ${CMAKE_SOURCE_DIR}/data/enums/class_name.yaml
)
bahamut_generate_shared_enum(item build_item_table
    ${CMAKE_SOURCE_DIR}/tools/codegen/build_enum_catalog.py
    ${CMAKE_SOURCE_DIR}/sql/item.sql
    ${CMAKE_SOURCE_DIR}/data/enums/item.yaml
)
bahamut_generate_shared_enum(crafting_facility build_crafting_facility
    ${CMAKE_SOURCE_DIR}/tools/codegen/build_bnpc_class_table.py
    ${CMAKE_SOURCE_DIR}/data/crafting_facility.yaml
    ${CMAKE_SOURCE_DIR}/data/enums/class_name.yaml
    ${CMAKE_SOURCE_DIR}/sql/actor_class.sql
)
bahamut_generate_shared_enum(aetheryte_topology build_aetheryte_topology
    ${CMAKE_SOURCE_DIR}/data/aetheryte_topology.yaml
)
bahamut_generate_shared_enum(materia_conversion build_materia_conversion
    ${CMAKE_SOURCE_DIR}/data/materia_conversion.yaml
)
bahamut_generate_shared_enum(consumable_rules build_consumable_lua_table
    ${CMAKE_SOURCE_DIR}/data/consumable_effects.yaml
    ${CMAKE_SOURCE_DIR}/sql/item.sql
    ${CMAKE_SOURCE_DIR}/data/status_effects.yaml
    ${CMAKE_SOURCE_DIR}/data/enums/modifier.yaml
)
add_custom_target(bahamut_generated_shared_enums DEPENDS ${BAHAMUT_SHARED_ENUM_STAMPS} ${BAHAMUT_SHARED_ENUM_HEADERS})
add_dependencies(bahamut_generated_enums bahamut_generated_shared_enums)

set(BAHAMUT_COMBAT_PARAMETERS_HEADER ${CMAKE_BINARY_DIR}/generated/data/combat_parameters.h)
set(BAHAMUT_COMBAT_PARAMETERS_STAMP ${CMAKE_BINARY_DIR}/generated/.combat_parameters_codegen.stamp)
bahamut_codegen_rule(
    OUTPUT ${BAHAMUT_COMBAT_PARAMETERS_STAMP} ${BAHAMUT_COMBAT_PARAMETERS_HEADER}
    COMMAND tools.codegen.build_combat_parameters
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/build_combat_parameters.py
        ${CMAKE_SOURCE_DIR}/data/combat_parameters.yaml
    COMMENT "Generate typed combat parameters"
)
add_custom_target(bahamut_generated_combat_parameters DEPENDS ${BAHAMUT_COMBAT_PARAMETERS_STAMP} ${BAHAMUT_COMBAT_PARAMETERS_HEADER})
add_dependencies(bahamut_generated_enums bahamut_generated_combat_parameters)

set(BAHAMUT_STARTER_PROFILES_HEADER ${CMAKE_BINARY_DIR}/generated/data/starter_profiles.h)
bahamut_codegen_rule(
    OUTPUT ${BAHAMUT_STARTER_PROFILES_HEADER}
    COMMAND tools.codegen.build_starter_profiles
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/build_starter_profiles.py
        ${CMAKE_SOURCE_DIR}/tools/codegen/common.py
        ${CMAKE_SOURCE_DIR}/tools/codegen/enum_pins.py
        ${CMAKE_SOURCE_DIR}/data/starter_profiles.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/initial_town.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/tribe.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/class_name.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/quest.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/aetheryte.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/zone.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/item.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/equipment.yaml
    COMMENT "Generate native starter class loadouts"
)
add_custom_target(bahamut_generated_starter_profiles DEPENDS ${BAHAMUT_STARTER_PROFILES_HEADER})
add_dependencies(bahamut_generated_enums bahamut_generated_starter_profiles)

set(BAHAMUT_ITEM_COMPATIBILITY_STAMP ${CMAKE_BINARY_DIR}/generated/.item_compatibility_codegen.stamp)
set(BAHAMUT_ITEM_COMPATIBILITY_HEADER ${CMAKE_BINARY_DIR}/generated/data/item_compatibility.h)
bahamut_codegen_rule(
    OUTPUT ${BAHAMUT_ITEM_COMPATIBILITY_STAMP} ${BAHAMUT_ITEM_COMPATIBILITY_HEADER}
    COMMAND tools.codegen.build_item_compatibility
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/build_item_compatibility.py
        ${CMAKE_SOURCE_DIR}/data/item_compatibility.yaml
    COMMENT "Generate item compatibility masks"
)
add_custom_target(
    bahamut_generated_item_compatibility
    DEPENDS ${BAHAMUT_ITEM_COMPATIBILITY_STAMP} ${BAHAMUT_ITEM_COMPATIBILITY_HEADER}
)

include(BahamutModules)

# Only listed modules contribute descriptors. A manifest or module.yaml that
# did not exist at configure time takes effect after the next configure.
bahamut_read_module_manifest(bahamutContentModuleNames)
set(bahamutModuleContentInputs)
foreach(bahamutModuleContentFile
    "${CMAKE_SOURCE_DIR}/modules/init.txt"
    "${CMAKE_SOURCE_DIR}/modules/init.local.txt")
    if(EXISTS "${bahamutModuleContentFile}")
        list(APPEND bahamutModuleContentInputs "${bahamutModuleContentFile}")
    endif()
endforeach()
set(bahamutModuleContentSelection "")
foreach(bahamutContentModuleName IN LISTS bahamutContentModuleNames)
    set(bahamutModuleContentFile "${CMAKE_SOURCE_DIR}/modules/${bahamutContentModuleName}/module.yaml")
    if(EXISTS "${bahamutModuleContentFile}")
        list(APPEND bahamutModuleContentInputs "${bahamutModuleContentFile}")
        string(APPEND bahamutModuleContentSelection "${bahamutContentModuleName} descriptor\n")
    else()
        string(APPEND bahamutModuleContentSelection "${bahamutContentModuleName}\n")
    endif()
endforeach()
# The configured selection is an input of its own, rewritten only when it
# changes: a manifest added with an old timestamp, or a removed module.yaml,
# would otherwise leave the generated header looking current.
set(bahamutModuleContentSelectionFile "${CMAKE_BINARY_DIR}/generated/.module_content_selection.txt")
set(bahamutModuleContentSelectionOld "<absent>")
if(EXISTS "${bahamutModuleContentSelectionFile}")
    file(READ "${bahamutModuleContentSelectionFile}" bahamutModuleContentSelectionOld)
endif()
if(NOT "${bahamutModuleContentSelectionOld}" STREQUAL "${bahamutModuleContentSelection}")
    file(WRITE "${bahamutModuleContentSelectionFile}" "${bahamutModuleContentSelection}")
endif()
list(APPEND bahamutModuleContentInputs "${bahamutModuleContentSelectionFile}")
set(BAHAMUT_MODULE_CONTENT_STAMP ${CMAKE_BINARY_DIR}/generated/.module_content_codegen.stamp)
set(BAHAMUT_MODULE_CONTENT_HEADER ${CMAKE_BINARY_DIR}/generated/data/module_content.generated.h)
add_custom_command(
    OUTPUT ${BAHAMUT_MODULE_CONTENT_STAMP} ${BAHAMUT_MODULE_CONTENT_HEADER}
    COMMAND ${Python3_EXECUTABLE} -m tools.codegen.build_module_content
        --root ${CMAKE_SOURCE_DIR}
        --build-dir ${CMAKE_BINARY_DIR}
    DEPENDS
        ${CMAKE_SOURCE_DIR}/tools/codegen/build_module_content.py
        ${CMAKE_SOURCE_DIR}/tools/codegen/enum_pins.py
        ${CMAKE_SOURCE_DIR}/tools/module_manifest.py
        ${CMAKE_SOURCE_DIR}/data/enums/class_name.yaml
        ${CMAKE_SOURCE_DIR}/data/enums/job_stone.yaml
        ${bahamutModuleContentInputs}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Generate content module tables"
    VERBATIM
)
add_custom_target(
    bahamut_generated_module_content
    DEPENDS ${BAHAMUT_MODULE_CONTENT_STAMP} ${BAHAMUT_MODULE_CONTENT_HEADER}
)

add_subdirectory(src/common)
add_subdirectory(src/auth)
add_subdirectory(src/lobby)
add_subdirectory(src/world)
add_subdirectory(src/map)

enable_testing()
add_subdirectory(src/test)
