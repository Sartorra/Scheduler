cmake_minimum_required(VERSION 3.21)
project(my_application LANGUAGES CXX)

find_package(Slint 1.19 QUIET)
if (NOT Slint_FOUND)
  message("Slint could not be located in the CMake module search path. Downloading it from Git and building it locally")
  include(FetchContent)
  FetchContent_Declare(
    Slint
    GIT_REPOSITORY https://github.com/slint-ui/slint.git
    GIT_TAG release/1
    SOURCE_SUBDIR api/cpp
  )
  FetchContent_MakeAvailable(Slint)
endif (NOT Slint_FOUND)

include(FetchContent)

# --- libcurl via FetchContent ---
set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAPS ON CACHE BOOL "" FORCE)

if(WIN32 AND NOT ANDROID)
    set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
    set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
elseif(ANDROID)
    set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(USE_SHARED_MBEDTLS_LIBRARY OFF CACHE BOOL "" FORCE)
    set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "" FORCE)

    set(_saved_c_flags "${CMAKE_C_FLAGS}")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-unterminated-string-initialization")

    FetchContent_Declare(
        mbedtls
        GIT_REPOSITORY https://github.com/Mbed-TLS/mbedtls.git
        GIT_TAG v3.6.2
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(mbedtls)

    set(CMAKE_C_FLAGS "${_saved_c_flags}")

    set(MBEDTLS_INCLUDE_DIR "${mbedtls_SOURCE_DIR}/include" CACHE PATH "" FORCE)
    set(MBEDTLS_LIBRARY "${mbedtls_BINARY_DIR}/library/libmbedtls.a" CACHE FILEPATH "" FORCE)
    set(MBEDX509_LIBRARY "${mbedtls_BINARY_DIR}/library/libmbedx509.a" CACHE FILEPATH "" FORCE)
    set(MBEDCRYPTO_LIBRARY "${mbedtls_BINARY_DIR}/library/libmbedcrypto.a" CACHE FILEPATH "" FORCE)
    set(MbedTLS_FOUND TRUE CACHE BOOL "" FORCE)

    set(BUILD_CURL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
    set(CURL_USE_MBEDTLS ON CACHE BOOL "" FORCE)
    set(CURL_CA_PATH "/system/etc/security/cacerts" CACHE STRING "" FORCE)
endif()

FetchContent_Declare(
    curl
    GIT_REPOSITORY https://github.com/curl/curl.git
    GIT_TAG curl-8_11_1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(curl)

set(scheduler_sources
    src/main.cpp
    src/net/https_client.cpp
    src/auth/auth_service.cpp
    src/components/login/login.cpp
    src/json/json.hpp
)

if(ANDROID)
    add_library(my_application SHARED ${scheduler_sources})
    target_compile_definitions(my_application PRIVATE NDEBUG)
else()
    add_executable(my_application ${scheduler_sources})
endif()

target_include_directories(my_application PRIVATE src)

target_link_libraries(my_application PRIVATE
    Slint::Slint
    CURL::libcurl
)
slint_target_sources(my_application .)

# On Windows, winit (Slint's windowing backend) needs Imm32 for IME support.
if (WIN32)
    target_link_libraries(my_application PRIVATE Imm32)
endif()

# On Windows, copy runtime DLLs next to the application binary so that they're found.
# The $<TARGET_RUNTIME_DLLS:...> list is empty when everything links statically, which
# would otherwise leave `cmake -E copy` with no source argument; fall back to a no-op
# ("cmake -E true") in that case.
if (WIN32)
    add_custom_command(TARGET my_application POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:my_application>>,copy,true> $<TARGET_RUNTIME_DLLS:my_application> $<TARGET_FILE_DIR:my_application>
        COMMAND_EXPAND_LISTS)
endif()