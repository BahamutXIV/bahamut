set(_ZeroMQ_ROOTS
    "${BAHAMUT_ZMQ_ROOT}"
    "${BAHAMUT_EXT_DIR}/zmq"
)

find_path(ZeroMQ_INCLUDE_DIR
    NAMES zmq/zmq.h
    HINTS ${_ZeroMQ_ROOTS}
    PATH_SUFFIXES
        include
)

find_library(ZeroMQ_LIBRARY_RELEASE
    NAMES libzmq_64 zmq libzmq
    HINTS ${_ZeroMQ_ROOTS}
    PATH_SUFFIXES
        lib
        lib64
)

find_library(ZeroMQ_LIBRARY_DEBUG
    NAMES libzmq-d_64
    HINTS ${_ZeroMQ_ROOTS}
    PATH_SUFFIXES
        lib
        lib64
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(ZeroMQ
    REQUIRED_VARS
        ZeroMQ_INCLUDE_DIR
        ZeroMQ_LIBRARY_RELEASE
)

if(ZeroMQ_FOUND AND NOT TARGET ZeroMQ::ZeroMQ)
    add_library(ZeroMQ::ZeroMQ STATIC IMPORTED)
    set_target_properties(ZeroMQ::ZeroMQ PROPERTIES
        IMPORTED_LOCATION "${ZeroMQ_LIBRARY_RELEASE}"
        INTERFACE_INCLUDE_DIRECTORIES "${ZeroMQ_INCLUDE_DIR}"
        INTERFACE_COMPILE_DEFINITIONS "ZMQ_STATIC"
    )
    if(ZeroMQ_LIBRARY_DEBUG)
        set_target_properties(ZeroMQ::ZeroMQ PROPERTIES
            IMPORTED_LOCATION_DEBUG "${ZeroMQ_LIBRARY_DEBUG}"
        )
    endif()
    if(WIN32)
        # Static libzmq needs the winsock stack it would otherwise pull in
        # through its DLL link line.
        set_property(TARGET ZeroMQ::ZeroMQ APPEND PROPERTY
            INTERFACE_LINK_LIBRARIES ws2_32 iphlpapi
        )
    endif()
endif()

unset(_ZeroMQ_ROOTS)
