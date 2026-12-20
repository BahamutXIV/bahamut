add_library(bahamut_spdlog INTERFACE)
target_include_directories(bahamut_spdlog
    INTERFACE
        "${BAHAMUT_SPDLOG_ROOT}/include"
)
target_compile_definitions(bahamut_spdlog
    INTERFACE
        SPDLOG_FMT_EXTERNAL
)
target_link_libraries(bahamut_spdlog
    INTERFACE
        bahamut_fmt
)
