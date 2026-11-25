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

# --- libcurl via FetchContent ---
set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAP ON CACHE BOOL "" FORCE)
set(CURL_DISABLE_LDAPS ON CACHE BOOL "" FORCE)

if(WIN32 AND NOT ANDROID)
    set(CURL_USE_SCHANNEL ON CACHE BOOL "" FORCE)
    set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
elseif(ANDROID)
    set(CURL_CA_PATH "/system/etc/security/cacerts" CACHE STRING "" FORCE)
endif()

FetchContent_Declare(
    curl
    GIT_REPOSITORY https://github.com/curl/curl.git
    GIT_TAG curl-8_11_1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(curl)

if(ANDROID)
    add_library(my_application SHARED src/main.cpp)
    target_compile_definitions(my_application PRIVATE NDEBUG)
else()
    add_executable(my_application src/main.cpp)
endif()

target_link_libraries(my_application PRIVATE
    Slint::Slint
    CURL::libcurl
)
slint_target_sources(my_application .)

# On Windows, copy runtime DLLs next to the application binary so that they're found.
if (WIN32)
    add_custom_command(TARGET my_application POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_RUNTIME_DLLS:my_application> $<TARGET_FILE_DIR:my_application>
        COMMAND_EXPAND_LISTS)
endif()