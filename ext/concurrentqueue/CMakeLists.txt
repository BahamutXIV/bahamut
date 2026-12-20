add_library(bahamut_concurrentqueue INTERFACE)
target_include_directories(bahamut_concurrentqueue
    SYSTEM INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
