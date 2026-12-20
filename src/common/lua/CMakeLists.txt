target_sources(bahamut_common
    PRIVATE
        name_lookup_key.cpp
        script_resolver.cpp
        wait_reason.cpp
)

if(TARGET LuaJIT::LuaJIT AND TARGET sol2::sol2)
    target_sources(bahamut_common
        PRIVATE
            lua_host.cpp
            lua_handles.cpp
            lua_cache.cpp
            lua_filewatcher.cpp
            lua_reloader.cpp
            module_manifest.cpp
    )
    target_link_libraries(bahamut_common
        PRIVATE
            bahamut_efsw
    )
endif()
