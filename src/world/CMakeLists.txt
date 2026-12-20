add_library(bahamut_world_core STATIC
    client_session.cpp
    client_session_admission.cpp
    client_session_handoff.cpp
    client_session_linkshell.cpp
    client_session_recruitment.cpp
    client_session_routing.cpp
    client_session_social.cpp
    deferred_backend_response.cpp
    http_server.cpp
    ipc_server.cpp
    ipc_server_admission.cpp
    ipc_server_recruitment.cpp
    ipc_server_routing.cpp
    ipc_server_search.cpp
    ipc_server_social.cpp
    listener_handlers.cpp
    service_init.cpp
    session_response.cpp
    world_engine.cpp
    world_session_key.cpp
    world_packet_processor.cpp
    world_peer.cpp
)

target_include_directories(bahamut_world_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bahamut_world_core
    PUBLIC
        bahamut_common
        bahamut_httplib
)

bahamut_precompile_headers(bahamut_world_core)

add_subdirectory(group)
add_subdirectory(linkshell)
add_subdirectory(route)

add_executable(bahamut_world
    main.cpp
)

target_link_libraries(bahamut_world
    PRIVATE
        bahamut_world_core
)
