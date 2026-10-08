cmake_minimum_required(VERSION 3.16)
project(cast VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

file(GLOB SOURCES src/*.c)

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
)

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(cast PRIVATE
        ${CAST_WARN_FLAGS}
        ${CAST_DEFINES}
        -O2
        -DNDEBUG
        -fstack-protector-strong
        $<$<NOT:$<BOOL:${WIN32}>>:-fstack-clash-protection>
        -D_FORTIFY_SOURCE=2
        $<$<NOT:$<BOOL:${WIN32}>>:-fPIE>
        -fvisibility=hidden
        -flto
        -fno-strict-aliasing
    )
    if(NOT WIN32)
        target_link_options(cast PRIVATE
            -pie
            -Wl,-z,relro
            -Wl,-z,now
            -Wl,-z,noexecstack
            -flto
        )
    else()
        target_link_options(cast PRIVATE -flto)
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
        $<$<NOT:$<BOOL:${WIN32}>>:-fsanitize=address,undefined,leak>
        $<$<BOOL:${WIN32}>:-fsanitize=address,undefined>
        -fno-sanitize-recover=all
    )
    if(NOT WIN32)
        target_link_options(cast PRIVATE
            -fsanitize=address,undefined,leak
        )
    else()
        target_link_options(cast PRIVATE
            -fsanitize=address,undefined
        )
    endif()
endif()

install(TARGETS cast DESTINATION bin)
