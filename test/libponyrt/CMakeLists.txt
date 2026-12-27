cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(libponyrt.tests VERSION ${PONYC_PROJECT_VERSION} LANGUAGES C CXX)

add_executable(libponyrt.tests
    util.cc
    asio/eventset.cc
    asio/ownership.cc
    asio/teardown.cc
    asio/unsubscribe.cc
    ds/fun.cc
    ds/hash.cc
    ds/list.cc
    gc/sections.cc
    gc/embed.cc
    gc/gc.cc
    gc/marklocal.cc
    gc/unowned.cc
    lang/process.cc
    lang/socket.cc
    lang/stdfd.cc
    mem/alloc.cc
    mem/heap.cc
    mem/pagemap.cc
    mem/pool.cc
    options/options.cc
    platform/threads.cc
    sched/cpu.cc
    sched/mpmcq.cc
    sched/scheduler.cc
    sched/start.cc
    sched/wake.cc
    tracing/tracing.cc
)

target_include_directories(libponyrt.tests
    PRIVATE ../../src/common
    PRIVATE ../../src/libponyrt
    PRIVATE ../../build/libs/include
)

target_link_libraries(libponyrt.tests
    PRIVATE libponyrt
    PRIVATE GTest::gtest
)

# On the ELF platforms (all but Windows and macOS), link with the script that
# marks the descriptor and constant sections, as ponyc does when it links a
# program. With a linker that can't use the script, the build links the tests
# without it, and the tests that need the sections skip.
if(NOT MSVC AND NOT APPLE)
    include(CheckLinkerFlag)
    # Check again on every configure, so a change of linker isn't hidden by a
    # cached answer.
    unset(PONY_LINKER_TAKES_SECTIONS_SCRIPT CACHE)
    check_linker_flag(CXX "LINKER:-T,${PONY_SECTIONS_LINKER_SCRIPT}"
        PONY_LINKER_TAKES_SECTIONS_SCRIPT)
    if(PONY_LINKER_TAKES_SECTIONS_SCRIPT)
        target_link_options(libponyrt.tests
            PRIVATE "LINKER:-T,${PONY_SECTIONS_LINKER_SCRIPT}")
        set_property(TARGET libponyrt.tests APPEND PROPERTY
            LINK_DEPENDS "${PONY_SECTIONS_LINKER_SCRIPT}")
    else()
        target_compile_definitions(libponyrt.tests
            PRIVATE PONY_TESTS_WITHOUT_SECTIONS_SCRIPT)
        message(WARNING "The linker can't use ${PONY_SECTIONS_LINKER_SCRIPT}; "
            "libponyrt.tests links without it and skips the tests that "
            "need it.")
    endif()
endif()

if (MSVC)
    target_link_libraries(libponyrt.tests PRIVATE dbghelp)
    # The Windows asio backend (sock_notify.c) calls Winsock directly
    # (closesocket, ProcessSocketNotifications), so the runtime now pulls in
    # ws2_32 wherever libponyrt is linked into an executable.
    target_link_libraries(libponyrt.tests PRIVATE Ws2_32)
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
    target_link_libraries(libponyrt.tests PRIVATE dl)
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "BSD")
    target_link_libraries(libponyrt.tests PRIVATE execinfo)
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "DragonFly")
    target_link_libraries(libponyrt.tests PRIVATE execinfo atomic)
else()
    target_link_libraries(libponyrt.tests PRIVATE atomic dl)
    target_link_options(libponyrt.tests PRIVATE "-static-libstdc++")
endif()

if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(libponyrt.tests PRIVATE "-static-libgcc")
endif()

# On the ELF platforms, a program linked with the runtime but without ponyc's
# linker script (PONY_SECTIONS_LINKER_SCRIPT).
if(NOT MSVC AND NOT APPLE)
    add_executable(libponyrt.noscript noscript/noscript.c)
    target_include_directories(libponyrt.noscript
        PRIVATE ../../src/common
        PRIVATE ../../src/libponyrt
    )
    target_link_libraries(libponyrt.noscript PRIVATE libponyrt)
    if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "BSD")
        target_link_libraries(libponyrt.noscript PRIVATE execinfo)
    elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "DragonFly")
        target_link_libraries(libponyrt.noscript PRIVATE execinfo atomic)
    else()
        target_link_libraries(libponyrt.noscript PRIVATE atomic dl)
    endif()
endif()
