cmake_minimum_required(VERSION 3.16)
project(cast VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

file(GLOB SOURCES src/*.c)
if(WIN32)
    enable_language(RC)
    list(APPEND SOURCES windows/cast.rc)
endif()

add_executable(cast ${SOURCES})
target_include_directories(cast PRIVATE src)

# Canonical flags live in scripts/build-flags.txt, shared with the
# bootstrap scripts and checked against Cast.toml by
# scripts/check-build-flags.py.
function(cast_read_build_flags section out_var)
    set(flags "")
    set(current "")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build-flags.txt" lines)
    foreach(line IN LISTS lines)
        string(STRIP "${line}" line)
        if(line STREQUAL "" OR line MATCHES "^#")
            continue()
        endif()
        if(line MATCHES "^\\[(.+)\\]$")
            set(current "${CMAKE_MATCH_1}")
            continue()
        endif()
        if(current STREQUAL section)
            list(APPEND flags "${line}")
        endif()
    endforeach()
    set(${out_var} "${flags}" PARENT_SCOPE)
endfunction()

if(WIN32)
    set(CAST_PLATFORM windows)
elseif(APPLE)
    set(CAST_PLATFORM macos)
else()
    set(CAST_PLATFORM linux)
endif()

cast_read_build_flags(warn CAST_WARN_FLAGS)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    cast_read_build_flags(warn.gnu CAST_GNU_WARN_FLAGS)
    list(APPEND CAST_WARN_FLAGS ${CAST_GNU_WARN_FLAGS})
endif()
option(CAST_WERROR "Treat compiler warnings as errors" OFF)
if(CAST_WERROR)
    list(APPEND CAST_WARN_FLAGS -Werror)
endif()

cast_read_build_flags(defines CAST_DEFINES)
cast_read_build_flags(defines.${CAST_PLATFORM} CAST_PLATFORM_DEFINES)
list(APPEND CAST_DEFINES ${CAST_PLATFORM_DEFINES})

option(CAST_SANITIZE "Build with AddressSanitizer, UndefinedBehaviorSanitizer and LeakSanitizer (non-Release default)" ON)
if(CAST_SANITIZE AND NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND WIN32)
    message(FATAL_ERROR "CAST_SANITIZE is not supported with MinGW on Windows (no sanitizer runtime); configure with -DCAST_SANITIZE=OFF or -DCMAKE_BUILD_TYPE=Release")
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    cast_read_build_flags(release CAST_PROFILE_FLAGS)
    cast_read_build_flags(release.${CAST_PLATFORM} CAST_PLATFORM_PROFILE_FLAGS)
    cast_read_build_flags(release.link CAST_LINK_FLAGS)
    cast_read_build_flags(release.link.${CAST_PLATFORM} CAST_PLATFORM_LINK_FLAGS)
else()
    cast_read_build_flags(debug CAST_PROFILE_FLAGS)
    cast_read_build_flags(debug.${CAST_PLATFORM} CAST_PLATFORM_PROFILE_FLAGS)
    cast_read_build_flags(debug.link CAST_LINK_FLAGS)
    cast_read_build_flags(debug.link.${CAST_PLATFORM} CAST_PLATFORM_LINK_FLAGS)
    if(NOT CAST_SANITIZE)
        list(FILTER CAST_PLATFORM_PROFILE_FLAGS EXCLUDE REGEX "^-fsanitize=")
        list(FILTER CAST_PLATFORM_PROFILE_FLAGS EXCLUDE REGEX "^-fno-sanitize-recover=")
        list(FILTER CAST_PLATFORM_LINK_FLAGS EXCLUDE REGEX "^-fsanitize=")
    endif()
endif()
list(APPEND CAST_PROFILE_FLAGS ${CAST_PLATFORM_PROFILE_FLAGS})
list(APPEND CAST_LINK_FLAGS ${CAST_PLATFORM_LINK_FLAGS})

# Embed the build commit for `cast --version`: CAST_BUILD_COMMIT
# from the environment (release workflows set it), else git HEAD,
# else "unknown".
set(CAST_BUILD_COMMIT "$ENV{CAST_BUILD_COMMIT}")
if(NOT CAST_BUILD_COMMIT MATCHES "^[0-9a-fA-F]+$")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND ${GIT_EXECUTABLE} -C ${CMAKE_CURRENT_SOURCE_DIR} rev-parse HEAD
            OUTPUT_VARIABLE CAST_BUILD_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET RESULT_VARIABLE CAST_GIT_RESULT)
        if(NOT CAST_GIT_RESULT EQUAL 0)
            set(CAST_BUILD_COMMIT "")
        endif()
    endif()
endif()
if(NOT CAST_BUILD_COMMIT MATCHES "^[0-9a-fA-F]+$")
    set(CAST_BUILD_COMMIT "unknown")
endif()
target_compile_definitions(cast PRIVATE CAST_BUILD_COMMIT="${CAST_BUILD_COMMIT}")

target_compile_options(cast PRIVATE
    ${CAST_WARN_FLAGS}
    ${CAST_DEFINES}
    ${CAST_PROFILE_FLAGS}
)
if(CAST_LINK_FLAGS)
    target_link_options(cast PRIVATE ${CAST_LINK_FLAGS})
endif()

install(TARGETS cast DESTINATION bin)
