find_path(OpenSSLBahamut_INCLUDE_DIR
    NAMES openssl/evp.h
    HINTS "${BAHAMUT_OPENSSL_ROOT}"
    PATH_SUFFIXES
        include
)

find_library(OpenSSLBahamut_CRYPTO_LIBRARY
    NAMES libcrypto crypto
    HINTS "${BAHAMUT_OPENSSL_ROOT}"
    PATH_SUFFIXES
        lib
        lib64
)

find_file(OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY
    NAMES libcrypto-3-x64.dll libcrypto-3.dll libcrypto.dll
    HINTS "${BAHAMUT_OPENSSL_ROOT}" ENV PATH
    PATH_SUFFIXES
        bin
        lib
        lib64
)

include(FindPackageHandleStandardArgs)
if(WIN32 AND (NOT OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY OR NOT EXISTS "${OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY}"))
    message(FATAL_ERROR "OpenSSL crypto runtime DLL is missing: ${OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY}. Supply libcrypto-3-x64.dll, libcrypto-3.dll or libcrypto.dll under BAHAMUT_OPENSSL_ROOT/bin, lib or lib64, then reconfigure with -DBAHAMUT_OPENSSL_ROOT=<dependency-root> -DOpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY=<runtime-dll>. See ext/README.md.")
endif()
find_package_handle_standard_args(OpenSSLBahamut
    REQUIRED_VARS
        OpenSSLBahamut_INCLUDE_DIR
        OpenSSLBahamut_CRYPTO_LIBRARY
)

if(OpenSSLBahamut_FOUND AND NOT TARGET OpenSSLBahamut::Crypto)
    if(WIN32 AND OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY)
        add_library(OpenSSLBahamut::Crypto SHARED IMPORTED)
        set_target_properties(OpenSSLBahamut::Crypto PROPERTIES
            IMPORTED_IMPLIB "${OpenSSLBahamut_CRYPTO_LIBRARY}"
            IMPORTED_LOCATION "${OpenSSLBahamut_CRYPTO_RUNTIME_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${OpenSSLBahamut_INCLUDE_DIR}"
            INTERFACE_COMPILE_DEFINITIONS "OPENSSL_SUPPRESS_DEPRECATED"
        )
    else()
        add_library(OpenSSLBahamut::Crypto UNKNOWN IMPORTED)
        set_target_properties(OpenSSLBahamut::Crypto PROPERTIES
            IMPORTED_LOCATION "${OpenSSLBahamut_CRYPTO_LIBRARY}"
            INTERFACE_INCLUDE_DIRECTORIES "${OpenSSLBahamut_INCLUDE_DIR}"
            INTERFACE_COMPILE_DEFINITIONS "OPENSSL_SUPPRESS_DEPRECATED"
        )
    endif()

    if(WIN32)
        set_target_properties(OpenSSLBahamut::Crypto PROPERTIES
            INTERFACE_LINK_LIBRARIES "crypt32;bcrypt;ws2_32;advapi32;user32"
        )
    endif()
endif()
