add_library(bahamut_detour STATIC
    Detour/Source/DetourAlloc.cpp
    Detour/Source/DetourAssert.cpp
    Detour/Source/DetourCommon.cpp
    Detour/Source/DetourNavMesh.cpp
    Detour/Source/DetourNavMeshBuilder.cpp
    Detour/Source/DetourNavMeshQuery.cpp
    Detour/Source/DetourNode.cpp
)

target_include_directories(bahamut_detour SYSTEM
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Detour/Include
)
