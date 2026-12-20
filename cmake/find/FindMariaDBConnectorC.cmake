find_path(MariaDBConnectorC_INCLUDE_DIR
    NAMES mysql.h
    HINTS "${BAHAMUT_MARIADB_ROOT}"
    PATH_SUFFIXES
        include
        include/mariadb
)

find_library(MariaDBConnectorC_LIBRARY
    NAMES libmariadb64 mariadb libmariadb
    HINTS "${BAHAMUT_MARIADB_ROOT}"
    PATH_SUFFIXES
        lib
        lib64
)

find_file(MariaDBConnectorC_RUNTIME_LIBRARY
    NAMES libmariadb64.dll libmariadb.dll mariadb.dll
    HINTS "${BAHAMUT_MARIADB_ROOT}" ENV PATH
    PATH_SUFFIXES
        bin
        lib
        lib64
)

include(FindPackageHandleStandardArgs)
if(WIN32 AND (NOT MariaDBConnectorC_RUNTIME_LIBRARY OR NOT EXISTS "${MariaDBConnectorC_RUNTIME_LIBRARY}"))
    message(FATAL_ERROR "MariaDB Connector/C runtime DLL is missing: ${MariaDBConnectorC_RUNTIME_LIBRARY}. Supply libmariadb64.dll, libmariadb.dll or mariadb.dll under BAHAMUT_MARIADB_ROOT/bin, lib or lib64, then reconfigure with -DBAHAMUT_MARIADB_ROOT=<dependency-root> -DMariaDBConnectorC_RUNTIME_LIBRARY=<runtime-dll>. See ext/README.md.")
endif()
find_package_handle_standard_args(MariaDBConnectorC
    REQUIRED_VARS
        MariaDBConnectorC_INCLUDE_DIR
        MariaDBConnectorC_LIBRARY
)

if(MariaDBConnectorC_FOUND AND NOT TARGET MariaDB::ConnectorC AND WIN32 AND MariaDBConnectorC_RUNTIME_LIBRARY)
    add_library(MariaDB::ConnectorC SHARED IMPORTED)
    set_target_properties(MariaDB::ConnectorC PROPERTIES
        IMPORTED_IMPLIB "${MariaDBConnectorC_LIBRARY}"
        IMPORTED_LOCATION "${MariaDBConnectorC_RUNTIME_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MariaDBConnectorC_INCLUDE_DIR}"
    )
elseif(MariaDBConnectorC_FOUND AND NOT TARGET MariaDB::ConnectorC)
    add_library(MariaDB::ConnectorC UNKNOWN IMPORTED)
    set_target_properties(MariaDB::ConnectorC PROPERTIES
        IMPORTED_LOCATION "${MariaDBConnectorC_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${MariaDBConnectorC_INCLUDE_DIR}"
    )
endif()
