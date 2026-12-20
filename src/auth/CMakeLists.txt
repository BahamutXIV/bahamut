add_library(bahamut_auth_core STATIC
    account_lookup.cpp
    account_session.cpp
    api_error.cpp
    auth_engine.cpp
    auth_login_settings.cpp
    clock.cpp
    json_io.cpp
    lockout_tracker.cpp
    rate_limiter.cpp
    service_init.cpp
    validation.cpp
)

target_include_directories(bahamut_auth_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/..
)

target_link_libraries(bahamut_auth_core
    PUBLIC
        bahamut_common
        bahamut_httplib
)

add_subdirectory(endpoints)

add_executable(bahamut_auth
    main.cpp
)

target_link_libraries(bahamut_auth
    PRIVATE
        bahamut_auth_core
)
