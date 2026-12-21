# version.cpp is generated from git describe output; the custom target below
# refreshes it every build so incremental builds after a new commit do not
# carry a stale identity. configure_file keeps the file's timestamp when the
# content is unchanged, so a same-HEAD rebuild recompiles at most this one TU.
set(bahamutVersionCppIn ${CMAKE_CURRENT_SOURCE_DIR}/version.cpp.in)
set(bahamutVersionCpp ${CMAKE_CURRENT_BINARY_DIR}/version.cpp)

set(BAHAMUT_SOURCE_DIR ${CMAKE_SOURCE_DIR})
set(BAHAMUT_VERSION_IN ${bahamutVersionCppIn})
set(BAHAMUT_VERSION_OUT ${bahamutVersionCpp})
include(${CMAKE_SOURCE_DIR}/cmake/project/BahamutGitVersion.cmake)
unset(BAHAMUT_SOURCE_DIR)
unset(BAHAMUT_VERSION_IN)
unset(BAHAMUT_VERSION_OUT)

add_custom_target(bahamut_git_version
    COMMAND ${CMAKE_COMMAND}
        -DBAHAMUT_SOURCE_DIR=${CMAKE_SOURCE_DIR}
        -DBAHAMUT_VERSION_IN=${bahamutVersionCppIn}
        -DBAHAMUT_VERSION_OUT=${bahamutVersionCpp}
        -P ${CMAKE_SOURCE_DIR}/cmake/project/BahamutGitVersion.cmake
    BYPRODUCTS ${bahamutVersionCpp}
    COMMENT "Refresh version.cpp from git describe"
)

add_library(bahamut_common STATIC
    application.cpp
    arguments.cpp
    build_identity.cpp
    env.cpp
    ipp.cpp
    ipc/ipc_envelope.cpp
    ipc/ipc_peer.cpp
    ipc/ipc_transport.cpp
    navmesh/detour_navmesh.cpp
    settings.cpp
    social/character_social.cpp
    settings_util.cpp
    timer_resolution.cpp
    yaml_parser.cpp
    zmq/dealer_endpoint.cpp
    zmq/endpoint.cpp
    zmq/router_endpoint.cpp
    zmq/zmq_service.cpp
    ${bahamutVersionCpp}
    $<$<PLATFORM_ID:Windows>:${CMAKE_CURRENT_SOURCE_DIR}/debug_windows.cpp>
    $<$<PLATFORM_ID:Linux>:${CMAKE_CURRENT_SOURCE_DIR}/debug_linux.cpp>
    $<$<PLATFORM_ID:Darwin>:${CMAKE_CURRENT_SOURCE_DIR}/debug_osx.cpp>
)

add_dependencies(
    bahamut_common
    bahamut_git_version
    bahamut_generated_enums
    bahamut_generated_item_compatibility
    bahamut_generated_module_content
)

target_include_directories(bahamut_common
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_BINARY_DIR}/generated
)

target_include_directories(bahamut_common
    SYSTEM PRIVATE
        ${BAHAMUT_PCG_ROOT}/include
)

target_link_libraries(bahamut_common
    PUBLIC
        bahamut_alpaca
        bahamut_asio
        bahamut_json
        bahamut_yaml
        bahamut_spdlog
)

target_link_libraries(bahamut_common
    PUBLIC
        OpenSSLBahamut::Crypto
)

if(WIN32 AND OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY)
    add_custom_command(TARGET bahamut_common POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${BAHAMUT_RUNTIME_DLL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY}"
            "${BAHAMUT_RUNTIME_DLL_DIR}"
    )
endif()

if(WIN32 AND LuaJIT_RUNTIME_LIBRARY)
    add_custom_command(TARGET bahamut_common POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${BAHAMUT_RUNTIME_DLL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${LuaJIT_RUNTIME_LIBRARY}"
            "${BAHAMUT_RUNTIME_DLL_DIR}"
    )
endif()

target_link_libraries(bahamut_common
    PUBLIC
        MariaDB::ConnectorC
)

if(WIN32 AND MariaDBConnectorC_RUNTIME_LIBRARY)
    add_custom_command(TARGET bahamut_common POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${BAHAMUT_RUNTIME_DLL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${MariaDBConnectorC_RUNTIME_LIBRARY}"
            "${BAHAMUT_RUNTIME_DLL_DIR}"
    )
endif()

target_link_libraries(bahamut_common
    PUBLIC
        LuaJIT::LuaJIT
        sol2::sol2
        Threads::Threads
        bahamut_concurrentqueue
)

target_link_libraries(bahamut_common
    PRIVATE
        bahamut_detour
        ZeroMQ::ZeroMQ
)

# cppzmq's zmq.hpp includes the plain C header unprefixed ("zmq.h"), while
# ZeroMQ::ZeroMQ's exported include dir only covers the "zmq/zmq.h" prefixed
# path our own code uses, so the internal transport headers need this
# subdirectory added directly.
target_include_directories(bahamut_common
    PRIVATE
        ${ZeroMQ_INCLUDE_DIR}/zmq
)

# winmm provides timeBeginPeriod/timeEndPeriod for the timer-resolution raise
# and is a usage requirement of consumers, so it stays PUBLIC. cpptrace,
# dbghelp, and psapi back the crash-dump tier's stack walk, symbolication,
# and process memory queries; only debug_windows.cpp calls into them, so
# they stay PRIVATE rather than leaking onto every target that links
# bahamut_common.
if(WIN32)
    target_link_libraries(bahamut_common PUBLIC winmm)
    target_link_libraries(bahamut_common PRIVATE cpptrace::cpptrace dbghelp psapi)
endif()

target_compile_definitions(bahamut_common
    PUBLIC
        SOL_LUAJIT=1
        # sol2 drops sol::nil on Apple by default.
        SOL_NO_NIL=0
)

add_subdirectory(auth)
add_subdirectory(crypto)
add_subdirectory(db)
add_subdirectory(hash)
add_subdirectory(log)
add_subdirectory(lua)
add_subdirectory(net)
add_subdirectory(protocol)
add_subdirectory(service)
add_subdirectory(zone)
