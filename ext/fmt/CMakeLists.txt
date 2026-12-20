add_library(bahamut_fmt INTERFACE)
target_include_directories(bahamut_fmt
    INTERFACE
        "${BAHAMUT_FMT_ROOT}/include"
)
target_compile_definitions(bahamut_fmt
    INTERFACE
        FMT_HEADER_ONLY=1
)

# fmt's base.h static_asserts a UTF-8 execution charset under MSVC.
if(MSVC)
    target_compile_options(bahamut_fmt INTERFACE /utf-8)
endif()
