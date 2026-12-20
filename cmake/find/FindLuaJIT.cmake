find_path(LuaJIT_INCLUDE_DIR
    NAMES lua.hpp
    HINTS "${BAHAMUT_LUAJIT_ROOT}"
    PATH_SUFFIXES
        include
        # Debian/Ubuntu libluajit-5.1-dev ships headers under luajit-2.1/.
        include/luajit-2.1
        luajit-2.1
)

find_library(LuaJIT_LIBRARY
    NAMES luajit luajit_64 luajit-5.1 libluajit libluajit_64 lua51
    HINTS "${BAHAMUT_LUAJIT_ROOT}"
    PATH_SUFFIXES lib lib64 bin
)

find_file(LuaJIT_RUNTIME_LIBRARY
    NAMES luajit.dll luajit_64.dll libluajit.dll libluajit_64.dll lua51.dll
    HINTS "${BAHAMUT_LUAJIT_ROOT}" ENV PATH
    PATH_SUFFIXES bin lib lib64
)

include(FindPackageHandleStandardArgs)
if(WIN32 AND (NOT LuaJIT_RUNTIME_LIBRARY OR NOT EXISTS "${LuaJIT_RUNTIME_LIBRARY}"))
    message(FATAL_ERROR "LuaJIT runtime DLL is missing: ${LuaJIT_RUNTIME_LIBRARY}. Supply luajit.dll, luajit_64.dll, libluajit.dll, libluajit_64.dll or lua51.dll under BAHAMUT_LUAJIT_ROOT/bin, lib or lib64, then reconfigure with -DBAHAMUT_LUAJIT_ROOT=<dependency-root> -DLuaJIT_RUNTIME_LIBRARY=<runtime-dll>. See ext/README.md.")
endif()
find_package_handle_standard_args(LuaJIT
    REQUIRED_VARS
        LuaJIT_INCLUDE_DIR
        LuaJIT_LIBRARY
)

if(LuaJIT_FOUND AND NOT TARGET LuaJIT::LuaJIT AND WIN32 AND LuaJIT_RUNTIME_LIBRARY)
    add_library(LuaJIT::LuaJIT SHARED IMPORTED)
    set_target_properties(LuaJIT::LuaJIT PROPERTIES
        IMPORTED_IMPLIB "${LuaJIT_LIBRARY}"
        IMPORTED_LOCATION "${LuaJIT_RUNTIME_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${LuaJIT_INCLUDE_DIR}"
    )
elseif(LuaJIT_FOUND AND NOT TARGET LuaJIT::LuaJIT)
    add_library(LuaJIT::LuaJIT UNKNOWN IMPORTED)
    set_target_properties(LuaJIT::LuaJIT PROPERTIES
        IMPORTED_LOCATION "${LuaJIT_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${LuaJIT_INCLUDE_DIR}"
    )
endif()
