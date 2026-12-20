# Vendored efsw (cross-platform file system watcher). Sources are split by
# platform the same way efsw's own build does: shared logic plus the Generic
# fallback backend always compile; Win32 gets ReadDirectoryChangesW, every
# other platform gets its native backend (inotify/kqueue/FSEvents) guarded
# internally by efsw's own EFSW_PLATFORM macros in base.hpp, so the non-Windows
# sources stay portable across POSIX targets without extra CMake branching.
set(EFSW_COMMON_SOURCES
    src/efsw/Debug.cpp
    src/efsw/DirectorySnapshot.cpp
    src/efsw/DirectorySnapshotDiff.cpp
    src/efsw/DirWatcherGeneric.cpp
    src/efsw/FileInfo.cpp
    src/efsw/FileSystem.cpp
    src/efsw/FileWatcher.cpp
    src/efsw/FileWatcherCWrapper.cpp
    src/efsw/FileWatcherGeneric.cpp
    src/efsw/FileWatcherImpl.cpp
    src/efsw/Log.cpp
    src/efsw/String.cpp
    src/efsw/System.cpp
    src/efsw/Watcher.cpp
    src/efsw/WatcherGeneric.cpp
)

if(WIN32)
    set(EFSW_PLATFORM_SOURCES
        src/efsw/FileWatcherWin32.cpp
        src/efsw/WatcherWin32.cpp
        src/efsw/platform/win/FileSystemImpl.cpp
        src/efsw/platform/win/SystemImpl.cpp
    )
else()
    set(EFSW_PLATFORM_SOURCES
        src/efsw/FileWatcherFSEvents.cpp
        src/efsw/FileWatcherInotify.cpp
        src/efsw/FileWatcherKqueue.cpp
        src/efsw/WatcherFSEvents.cpp
        src/efsw/WatcherInotify.cpp
        src/efsw/WatcherKqueue.cpp
        src/efsw/platform/posix/FileSystemImpl.cpp
        src/efsw/platform/posix/SystemImpl.cpp
    )
endif()

add_library(bahamut_efsw STATIC
    ${EFSW_COMMON_SOURCES}
    ${EFSW_PLATFORM_SOURCES}
)

target_include_directories(bahamut_efsw SYSTEM PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_include_directories(bahamut_efsw PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(APPLE)
    # FSEvents backend needs these frameworks at link time.
    target_link_libraries(bahamut_efsw PRIVATE
        "-framework CoreFoundation"
        "-framework CoreServices"
    )
endif()

# Third-party drop: no warnings-as-errors baseline (added below in the top
# level CMakeLists.txt only for first-party targets created after this one).
