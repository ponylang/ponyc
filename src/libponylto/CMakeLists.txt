cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(libponylto VERSION ${PONYC_PROJECT_VERSION} LANGUAGES CXX)

add_library(libponylto STATIC
    align_stack_objects.cc
    copy_stack_roots.cc
    fold_joined_tests.cc
    fold_tag_tests.cc
    gc_actor.cc
    gc_calls.cc
    gc_maps.cc
    heap_to_stack.cc
    idle_polls.cc
    imported_constants.cc
    inline_remaining_alloc.cc
    native_store_checks.cc
    noalloc_check.cc
    noalloc_records.cc
    plugin.cc
    remove_covered_polls.cc
    simplify_allocating_functions.cc
    unswitch_polled_loops.cc
)

target_include_directories(libponylto
    PRIVATE ../../build/libs/include
)

if(MSVC)
    target_compile_options(libponylto PRIVATE /wd4624)
endif()
