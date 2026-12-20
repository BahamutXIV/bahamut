add_library(bahamut_alpaca INTERFACE)
target_include_directories(bahamut_alpaca
    SYSTEM INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
