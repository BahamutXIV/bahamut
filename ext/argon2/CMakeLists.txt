add_library(bahamut_argon2 STATIC
    src/argon2.c
    src/core.c
    src/encoding.c
    src/ref.c
    src/thread.c
    src/blake2/blake2b.c
)

target_include_directories(bahamut_argon2
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

set_target_properties(bahamut_argon2 PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if(MSVC)
    target_compile_definitions(bahamut_argon2
        PRIVATE
            _CRT_SECURE_NO_WARNINGS
    )
endif()
