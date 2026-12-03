cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(libponylto VERSION ${PONYC_PROJECT_VERSION} LANGUAGES CXX)

add_library(libponylto STATIC
    copy_stack_roots.cc
    gc_calls.cc
    gc_maps.cc
    heap_to_stack.cc
    noalloc_check.cc
    plugin.cc
)

target_include_directories(libponylto
    PRIVATE ../../build/libs/include
)

if(MSVC)
    target_compile_options(libponylto PRIVATE /wd4624)
endif()
