# Content module manifest reader for configure-time consumers.
#
# The effective list is modules/init.txt, then modules/init.local.txt (the
# same list the Lua loader and dbtool read). Blank lines and # comments are
# ignored, a trailing slash is dropped, and a duplicate keeps its first
# occurrence. Either file may be absent.

# Sets outVar in the caller's scope to the ordered module names.
function(bahamut_read_module_manifest outVar)
    set(manifests
        "${CMAKE_SOURCE_DIR}/modules/init.txt"
        "${CMAKE_SOURCE_DIR}/modules/init.local.txt")
    set(moduleNames)
    foreach(manifest IN LISTS manifests)
        if(NOT EXISTS "${manifest}")
            continue()
        endif()

        # Only an existing file is a configure dependency: a missing one can force
        # a re-run on every build with some generators.
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
        file(STRINGS "${manifest}" manifestLines)

        # Read each file's lines directly: appending them to one list would drop
        # file(STRINGS)'s semicolon escapes and split a comment into entries.
        foreach(line IN LISTS manifestLines)
            string(FIND "${line}" "#" commentIndex)
            if(NOT commentIndex EQUAL -1)
                string(SUBSTRING "${line}" 0 ${commentIndex} line)
            endif()

            string(STRIP "${line}" moduleName)
            while(moduleName MATCHES "/$")
                string(REGEX REPLACE "/+$" "" moduleName "${moduleName}")
            endwhile()

            if(NOT "${moduleName}" STREQUAL "" AND NOT moduleName IN_LIST moduleNames)
                list(APPEND moduleNames "${moduleName}")
            endif()
        endforeach()
    endforeach()

    set(${outVar} "${moduleNames}" PARENT_SCOPE)
endfunction()
