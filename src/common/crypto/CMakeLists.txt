target_sources(bahamut_common
    PRIVATE
        argon2_hasher.cpp
        ipc_nonce.cpp
        lobby_secure_crypto.cpp
        world_session_key.cpp
)

target_link_libraries(bahamut_common
    PUBLIC
        bahamut_argon2
)
