add_library(bahamut_lobby_core STATIC
    first_packet.cpp
    listener_handlers.cpp
    lobby_client_session.cpp
    lobby_engine.cpp
    lobby_packet_processor.cpp
)

target_include_directories(bahamut_lobby_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(bahamut_lobby_core
    PUBLIC
        bahamut_common
)

add_subdirectory(character)
add_subdirectory(data)
add_subdirectory(packets)
add_subdirectory(session)

add_executable(bahamut_lobby
    main.cpp
)

target_link_libraries(bahamut_lobby
    PRIVATE
        bahamut_lobby_core
)
