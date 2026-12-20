# Bahamut compiler-warning baseline.
#
# Defines an INTERFACE target `bahamut_warnings` that carries a strict warning
# level for Bahamut's own first-party translation units. The root CMakeLists
# links it into every Bahamut target (via link_libraries) after the ext/
# subdirectories are added, so vendored dependencies under ext/ never inherit it.
#
# Third-party and standard-library headers stay quiet: Bahamut includes its own
# headers with quotes and all external/standard headers with angle brackets, so
# on MSVC angle-bracket includes are treated as external and silenced. Warnings
# originating in Bahamut .cpp bodies and quoted headers are still reported.
#
# Warnings are errors by default: the first-party baseline builds clean under
# /W4, so a newly introduced warning fails the build. Configure with
# -DBAHAMUT_WARNINGS_AS_ERRORS=OFF to downgrade them back to plain warnings when
# a new compiler or dependency surfaces something that needs incremental triage.

option(BAHAMUT_WARNINGS_AS_ERRORS "Treat Bahamut compiler warnings as errors" ON)

add_library(bahamut_warnings INTERFACE)

if(MSVC)
    target_compile_options(bahamut_warnings INTERFACE /W4)

    # /external:* requires MSVC 16.10 (1929) or newer. Older toolsets simply run
    # /W4 without external suppression rather than failing to configure.
    if(MSVC_VERSION GREATER_EQUAL 1929)
        target_compile_options(bahamut_warnings INTERFACE
            /external:anglebrackets
            /external:W0
        )
    endif()

    if(BAHAMUT_WARNINGS_AS_ERRORS)
        target_compile_options(bahamut_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(bahamut_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
    )

    if(BAHAMUT_WARNINGS_AS_ERRORS)
        target_compile_options(bahamut_warnings INTERFACE -Werror)
    endif()
endif()
