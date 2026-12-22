add_library(bahamut_httplib INTERFACE)
target_include_directories(bahamut_httplib
    INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
)
# The default queue of 5 drops connections that arrive together.
target_compile_definitions(bahamut_httplib INTERFACE CPPHTTPLIB_LISTEN_BACKLOG=128)
