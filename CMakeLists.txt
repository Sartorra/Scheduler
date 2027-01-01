cmake_minimum_required(VERSION 3.21)
project(scheduler LANGUAGES C CXX)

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
    # curl's examples and tests both have a "resolve" program, which collides in Gradle's shared output folder.
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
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

# --- Monocypher (Argon2id, XChaCha20-Poly1305) ---
# It ships no CMakeLists.txt, so this only downloads it.
FetchContent_Declare(
    monocypher
    GIT_REPOSITORY https://github.com/LoupVaillant/Monocypher.git
    GIT_TAG 4.0.2
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR src
)
FetchContent_MakeAvailable(monocypher)
add_library(monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c)
target_include_directories(monocypher PUBLIC ${monocypher_SOURCE_DIR}/src)

set(scheduler_sources
    src/main.cpp
    src/net/https_client.cpp
    src/auth/auth_service.cpp
    src/crypto/crypto.cpp
    src/crypto/e2e.cpp
    src/schedule_handler/schedule_service.cpp
    src/components/login/login.cpp
    src/components/settings/settings.cpp
    src/settings/settings_service.cpp
    src/components/schedule/schedule.cpp
    src/components/confirm/confirm.cpp
    src/components/entry/entry.cpp
    src/components/pin/pin.cpp
    src/components/push_back/push_back.cpp
    src/components/sessions/sessions.cpp
    src/components/theme/theme.cpp
    src/vault/key_store.cpp
    src/reminders/notification.cpp
    src/reminders/reminder_service.cpp
    src/components/schedule/local_time.cpp
    src/components/entry_form/feature_fields.cpp
    src/features/entry_time.cpp
    src/time/time_zone.cpp
    src/android/jni.cpp
    src/background/services.cpp
    src/background/sync.cpp
    src/json/json.hpp
)

if(ANDROID)
    add_library(scheduler SHARED ${scheduler_sources})
    target_compile_definitions(scheduler PRIVATE NDEBUG)
else()
    add_executable(scheduler ${scheduler_sources})
endif()

target_include_directories(scheduler PRIVATE src)

# --- Server ---
# The build configuration picks the server: Debug (or no build type) is for development.
set(SCHEDULER_DEV_SERVER_URL "http://127.0.0.1:8080" CACHE STRING "Server used by Debug builds")
set(SCHEDULER_RELEASE_SERVER_URL "https://sartorra.ca/scheduler" CACHE STRING "Server used by Release builds")
set(is_release "$<CONFIG:Release,RelWithDebInfo,MinSizeRel>")
target_compile_definitions(scheduler PRIVATE
    SCHEDULER_SERVER_URL="$<IF:${is_release},${SCHEDULER_RELEASE_SERVER_URL},${SCHEDULER_DEV_SERVER_URL}>"
    # Keeps a release build's saved files apart from a development build's.
    SCHEDULER_DATA_PREFIX="$<${is_release}:release->"
)

# A Windows release build opens no console window; a Debug build keeps it for the logs.
if(WIN32)
    set_target_properties(scheduler PROPERTIES WIN32_EXECUTABLE "${is_release}")
    if(MSVC)
        # A GUI program is otherwise expected to start at WinMain.
        target_link_options(scheduler PRIVATE "$<${is_release}:/ENTRY:mainCRTStartup>")
    endif()
endif()

target_link_libraries(scheduler PRIVATE
    Slint::Slint
    CURL::libcurl
    monocypher
)
slint_target_sources(scheduler .)

if(ANDROID)
    target_link_libraries(scheduler PRIVATE log)
endif()

# On Windows, winit (Slint's windowing backend) needs Imm32 for IME support.
if (WIN32)
    target_link_libraries(scheduler PRIVATE Imm32 Bcrypt Crypt32 Advapi32 windowsapp)
endif()

# On Windows, copy runtime DLLs next to the application binary so that they're found.
# The $<TARGET_RUNTIME_DLLS:...> list is empty when everything links statically, which
# would otherwise leave `cmake -E copy` with no source argument; fall back to a no-op
# ("cmake -E true") in that case.
if (WIN32)
    add_custom_command(TARGET scheduler POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:scheduler>>,copy,true> $<TARGET_RUNTIME_DLLS:scheduler> $<TARGET_FILE_DIR:scheduler>
        COMMAND_EXPAND_LISTS)
endif()