cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

file(STRINGS "../VERSION" PONYC_PROJECT_VERSION)
project(ponyclibs VERSION ${PONYC_PROJECT_VERSION} LANGUAGES C CXX)

include(ExternalProject)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

if(NOT DEFINED PONYC_LIBS_BUILD_TYPE)
    set(PONYC_LIBS_BUILD_TYPE Release)
endif()

# System information
message("-- CMAKE_SYSTEM_INFO_FILE: ${CMAKE_SYSTEM_INFO_FILE}")
message("-- CMAKE_SYSTEM_NAME:      ${CMAKE_SYSTEM_NAME}")
message("-- CMAKE_SYSTEM_PROCESSOR: ${CMAKE_SYSTEM_PROCESSOR}")
message("-- CMAKE_SYSTEM:           ${CMAKE_SYSTEM}")

set(_compiler_arch ${CMAKE_C_COMPILER_ARCHITECTURE_ID})
if("${_compiler_arch}" STREQUAL "")
    set(_compiler_arch ${CMAKE_SYSTEM_PROCESSOR})
endif()

message("Compiler architecture is ${_compiler_arch}")

if(NOT MSVC)
    if((NOT DEFINED PONY_PIC_FLAG) OR (PONY_PIC_FLAG STREQUAL ""))
        set(PONY_PIC_FLAG "-fpic")
    endif()
endif()

# ExternalProject_Add does not forward this project's compiler to the gbenchmark
# and googletest sub-builds; only the generator carries over. So on a
# single-config generator (Make/Ninja) the sub-builds pick their compiler from
# the CC/CXX environment and ignore a CMAKE_C_COMPILER/CMAKE_CXX_COMPILER set on
# this project (e.g. via a preset's cacheVariables). When those disagree -- a
# preset pinning clang while the environment's default cc is gcc -- gtest builds
# with gcc while LLVM (an add_subdirectory, which does inherit the compiler)
# builds with clang. On aarch64 that mismatch broke the debug link: gcc's -fpic
# gtest overflowed the small-model GOT in libponyc.tests where clang's did not.
# Forward the compiler explicitly so the sub-builds match. MSVC selects its
# compiler through the generator/toolset, which ExternalProject does carry over,
# so leave it alone there.
set(PONYC_LIBS_COMPILER_ARGS "")
if(NOT MSVC)
    set(PONYC_LIBS_COMPILER_ARGS
        -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
        -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER})
endif()

# Libraries

# The MSVC generator injects /EHsc (C++ exceptions) into the default CXX flags
# for MSVC proper, but not for clang-cl. Pass it explicitly so sub-builds that
# use exceptions (Google Benchmark's test suite) compile under clang-cl.
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    set(PONY_PIC_FLAG "/EHsc")
endif()

set(PONYC_GBENCHMARK_URL https://github.com/google/benchmark/archive/v1.9.5.tar.gz
    CACHE STRING "Google Benchmark source archive")
ExternalProject_Add(gbenchmark
    URL ${PONYC_GBENCHMARK_URL}
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=${PONYC_LIBS_BUILD_TYPE} -DCMAKE_INSTALL_PREFIX=${CMAKE_INSTALL_PREFIX} ${PONYC_LIBS_COMPILER_ARGS} -DBENCHMARK_ENABLE_GTEST_TESTS=OFF -DBENCHMARK_ENABLE_WERROR=OFF -DCMAKE_CXX_FLAGS=${PONY_PIC_FLAG} --no-warn-unused-cli
)

set(PONYC_GOOGLETEST_URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
    CACHE STRING "GoogleTest source archive")

ExternalProject_Add(googletest
    URL ${PONYC_GOOGLETEST_URL}
    CMAKE_ARGS -DCMAKE_BUILD_TYPE=${PONYC_LIBS_BUILD_TYPE} -DCMAKE_INSTALL_PREFIX=${CMAKE_INSTALL_PREFIX} ${PONYC_LIBS_COMPILER_ARGS} -DCMAKE_CXX_FLAGS=${PONY_PIC_FLAG} -Dgtest_force_shared_crt=ON --no-warn-unused-cli
)

include(llvm/prepare.cmake)
ponyc_llvm_source(llvm_source)

if(DEFINED PONYC_CONFIGURED_LLVM_SOURCE AND NOT PONYC_CONFIGURED_LLVM_SOURCE STREQUAL llvm_source)
    message(FATAL_ERROR "Choose a separate libraries build directory for ${llvm_source}.")
endif()
set(PONYC_CONFIGURED_LLVM_SOURCE "${llvm_source}" CACHE INTERNAL "LLVM source for this build directory")
set(llvm_binary "${CMAKE_CURRENT_BINARY_DIR}/llvm-build")

message("Building targets: ${LLVM_TARGETS_TO_BUILD}")

set(LLVM_ENABLE_BINDINGS OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_ENABLE_OCAMLDOC OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
# Historically disabled on macOS to fix an LLVM build failure there. On
# other platforms keep LLVM's default (ON) so PIE-default distributions
# can link the resulting static libs into pony-lsp and pony-lint.
if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
    set(LLVM_ENABLE_PIC OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
endif()
# We statically link LLVM and don't use its plugin infrastructure. Disable
# explicitly so it doesn't track LLVM_ENABLE_PIC: on OpenBSD that pulls in
# the Bye example, whose include of llvm/CodeGen/GenVT.inc resolves to the
# base-system header in /usr/include/llvm before tablegen has generated the
# in-tree one, producing a macro-signature mismatch.
set(LLVM_ENABLE_PLUGINS OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_ENABLE_TERMINFO OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_ENABLE_WARNINGS OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_ENABLE_Z3_SOLVER OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_INCLUDE_BENCHMARKS OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_INCLUDE_TESTS OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_TOOL_REMARKS_SHLIB_BUILD OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
# A no-op PonyLTO stub (lib/ponylto_stub.cc) is registered as an LLVM static
# extension so that any tool linking LLVMExtensions can resolve
# getPonyLTOPluginInfo.  That makes lld linkable, so LLD_BUILD_TOOLS is ON.
# The remaining tools stay off — ponyc doesn't need them, and skipping them
# saves build time.
set(LLVM_TOOL_LTO_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLVM_TOOL_LLVM_LTO_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLVM_TOOL_LLVM_LTO2_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLVM_TOOL_BUGPOINT_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLVM_TOOL_GOLD_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLVM_TOOL_OPT_BUILD OFF CACHE BOOL "ponyc: not needed")
set(CLANG_TOOL_CLANG_SHLIB_BUILD OFF CACHE BOOL "ponyc: not needed")
set(CLANG_TOOL_CLANG_IMPORT_TEST_BUILD OFF CACHE BOOL "ponyc: not needed")
set(LLD_BUILD_TOOLS ON CACHE BOOL "ponyc: build the lld driver binary (stub resolves getPonyLTOPluginInfo)" FORCE)
if(NOT MSVC)
  set(LLVM_ENABLE_ZLIB FORCE_ON CACHE STRING "ponyc specific override of LLVM cache entry")
else()
  set(LLVM_ENABLE_ZLIB OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
endif()
set(LLVM_ENABLE_ZSTD OFF CACHE BOOL "ponyc specific override of LLVM cache entry")
set(LLVM_ENABLE_LIBXML2 OFF CACHE BOOL "ponyc specific override of LLVM cache entry")

if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.14")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mmacosx-version-min=10.14")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libc++ -mmacosx-version-min=10.14")
endif()

set(LLVM_ENABLE_PROJECTS "lld;clang" CACHE STRING "ponyc: build LLD and clang as LLVM sub-projects")

# ponyc consumes clang as a set of static libraries (gencshim's in-process shim
# compiles) plus the resource headers, so skip the clang driver binary and
# the other tool executables (verified: ~0.8G less in the install). The
# resource headers (clang-resource-headers) are part of the library build
# and unaffected. Note the analyzer archives and the libclang dylibs are
# library components that build regardless; CLANG_ENABLE_STATIC_ANALYZER
# only stops the (not-built) driver from wiring the analyzer in.
set(CLANG_BUILD_TOOLS OFF CACHE BOOL "ponyc specific override of clang cache entry")
set(CLANG_ENABLE_STATIC_ANALYZER OFF CACHE BOOL "ponyc specific override of clang cache entry")

# clang-fuzzer is clang's libFuzzer harness; ponyc never uses it. Its
# handle-llvm object library (clangHandleLLVM) reaches into LLVM internals and
# has a fragile build dependency on a generated header (TargetLibraryInfo.inc)
# that races under parallel builds -- it broke the OpenBSD libs build, whose
# -j4 timing lost the race while every other platform happened to win it.
# add_clang_subdirectory gates each tool on a CLANG_TOOL_<NAME>_BUILD option
# (AddLLVM.cmake's add_llvm_subdirectory), so turning this off skips the whole
# clang-fuzzer subtree on every platform.
set(CLANG_TOOL_CLANG_FUZZER_BUILD OFF CACHE BOOL "ponyc: skip the unused clang-fuzzer subtree")

# PonyLTO stub — see ponylto_stub.cc.  Define the target before
# add_subdirectory so process_llvm_pass_plugins (called at the end of
# the LLVM build) can set link properties on it.
add_library(PonyLTO STATIC ponylto_stub.cc)
set_target_properties(PonyLTO PROPERTIES CXX_STANDARD 17)
target_include_directories(PonyLTO PRIVATE
    "${llvm_source}/llvm/include"
    "${llvm_binary}/include"
)
set_property(GLOBAL APPEND PROPERTY LLVM_STATIC_EXTENSIONS PonyLTO)
set_property(GLOBAL APPEND PROPERTY LLVM_EXPORTS PonyLTO)
install(TARGETS PonyLTO
    EXPORT LLVMExports
    ARCHIVE DESTINATION lib COMPONENT PonyLTO)

add_subdirectory("${llvm_source}/llvm" "${llvm_binary}")

install(DIRECTORY "${llvm_source}/compiler-rt/lib/builtins/"
    DESTINATION share/pony/compiler-rt-builtins)
