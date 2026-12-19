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

set(CAST_WARN_FLAGS
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wconversion
    -Wsign-conversion
    -Wdouble-promotion
    -Wformat=2
    $<$<C_COMPILER_ID:GNU>:-Wformat-overflow=2>
    $<$<C_COMPILER_ID:GNU>:-Wformat-truncation=2>
    -Wundef
    -Wuninitialized
    -Wunused
    -Wstrict-prototypes
    -Wmissing-prototypes
    -Wmissing-declarations
    -Wredundant-decls
    -Wnested-externs
    -Wold-style-definition
    -Wwrite-strings
    -Wcast-qual
    -Wcast-align
    -Wpointer-arith
    -Wswitch-enum
    -Wmissing-field-initializers
    -Wnull-dereference
    -Wimplicit-fallthrough
)

set(CAST_DEFINES
    -D_POSIX_C_SOURCE=200809L
    -D_XOPEN_SOURCE=700
    $<$<PLATFORM_ID:Darwin>:-D_DARWIN_C_SOURCE>
    $<$<PLATFORM_ID:Windows>:-D__USE_MINGW_ANSI_STDIO=1>
)

option(CAST_SANITIZE "Build with AddressSanitizer, UndefinedBehaviorSanitizer and LeakSanitizer (non-Release default)" ON)
if(CAST_SANITIZE AND NOT CMAKE_BUILD_TYPE STREQUAL "Release" AND WIN32)
    message(FATAL_ERROR "CAST_SANITIZE is not supported with MinGW on Windows (no sanitizer runtime); configure with -DCAST_SANITIZE=OFF or -DCMAKE_BUILD_TYPE=Release")
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(cast PRIVATE
        ${CAST_WARN_FLAGS}
        ${CAST_DEFINES}
        -O2
        -DNDEBUG
        -fstack-protector-strong
        $<$<PLATFORM_ID:Linux>:-fstack-clash-protection>
        $<$<NOT:$<PLATFORM_ID:Darwin>>:-D_FORTIFY_SOURCE=2>
        $<$<PLATFORM_ID:Linux>:-fPIE>
        -fvisibility=hidden
        -flto
        -fno-strict-aliasing
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(cast PRIVATE
            -pie
            -Wl,-z,relro
            -Wl,-z,now
            -Wl,-z,noexecstack
            -flto=auto
        )
    elseif(WIN32)
        target_link_options(cast PRIVATE -flto=auto -static -static-libgcc)
    else()
        target_link_options(cast PRIVATE -flto=auto)
    endif()
else()
    target_compile_options(cast PRIVATE
        ${CAST_WARN_FLAGS}
        ${CAST_DEFINES}
        -Og
        -g3
        -fno-omit-frame-pointer
        -fstack-protector-all
        -D_FORTIFY_SOURCE=1
        -D_GLIBCXX_DEBUG
    )
    if(CAST_SANITIZE)
        target_compile_options(cast PRIVATE
            $<$<PLATFORM_ID:Linux>:-fsanitize=address,undefined,leak>
            $<$<NOT:$<PLATFORM_ID:Linux>>:-fsanitize=address,undefined>
            -fno-sanitize-recover=all
        )
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            target_link_options(cast PRIVATE
                -fsanitize=address,undefined,leak
            )
        else()
            target_link_options(cast PRIVATE
                -fsanitize=address,undefined
            )
        endif()
    endif()
endif()

install(TARGETS cast DESTINATION bin)
