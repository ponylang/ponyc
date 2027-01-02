cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

file(STRINGS "VERSION" PONYC_PROJECT_VERSION)

# The minimum macOS version for Pony's own macOS binaries and, by default, for
# programs that ponyc compiles. CMake reads CMAKE_OSX_DEPLOYMENT_TARGET when
# project() sets up the toolchain, so it has to be set first; subdirectories
# inherit it.
set(PONY_OSX_PLATFORM 13.0.0)
set(CMAKE_OSX_DEPLOYMENT_TARGET ${PONY_OSX_PLATFORM})

# List each static library once on a link line when the linker needs it only
# once. Apple's linker warns about a library that is listed twice. The default
# is for the subdirectories: cmake_minimum_required resets the policy in each.
foreach(_policy CMP0156 CMP0179)
    if(POLICY ${_policy})
        cmake_policy(SET ${_policy} NEW)
        set(CMAKE_POLICY_DEFAULT_${_policy} NEW)
    endif()
endforeach()

project(Pony VERSION ${PONYC_PROJECT_VERSION} LANGUAGES C CXX)

# Grab the PonyC version number from the "VERSION" source file. When building in
# a git checkout, append the short commit sha; from a release tarball (no .git,
# or git unavailable) use the bare version.
#
# This configure-time copy is used only for install paths (see
# PONY_VERSIONED_DIR below) and the Windows active-version marker.
if(DEFINED PONYC_VERSION)
    set(_ponyc_version_overridden TRUE)
else()
    set(_ponyc_version_overridden FALSE)
    set(PONYC_VERSION "${PONYC_PROJECT_VERSION}")
    if(EXISTS "${CMAKE_SOURCE_DIR}/.git")
        execute_process(
            COMMAND git rev-parse --short HEAD
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            OUTPUT_VARIABLE GIT_REVISION
            OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE GIT_REVISION_RESULT
        )
        if(GIT_REVISION_RESULT EQUAL 0 AND NOT GIT_REVISION STREQUAL "")
            set(PONYC_VERSION "${PONYC_PROJECT_VERSION}-${GIT_REVISION}")
        endif()
    endif()
endif()

# Uncomment this to show build commands
# set(CMAKE_VERBOSE_MAKEFILE ON)

# We require C++17 (because LLVM does)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# use= build-option validation. Parses and validates the PONY_USES string and
# sets the PONY_USE_* variables the blocks below consume.
#
# LOAD-BEARING PLACEMENT: keep this include between project() above and the
# find_package(LLVM ...) calls below.
#  - Below project(): the checks read CMAKE_HOST_SYSTEM_NAME (BSD rejections)
#    and MSVC (the Windows allowlist), which project() populates.
#  - Above find_package(LLVM): the BSD reject scripts run `cmake ...
#    -DPONY_USES=<unsupported>` on a no-libs checkout and grep for "not supported
#    on <OS>"; below find_package it would fail with "LLVM not found" instead.
# It also runs before the PONY_USE_* consumption blocks below.
# See cmake/PonyUses.cmake.
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PonyUses.cmake)

# ponyc builds in exactly two configurations, "debug" and "release", and the
# configuration name is also the name of the output directory (build/<config>).
# Two things depend on getting that name right, so reject anything else here,
# where the message is clear, rather than let it fail later:
#  - The name is used as a path segment in lowercase throughout the tree
#    (build/debug, build/release), so a capitalized "Release" would build into
#    build/Release, which none of those lowercase paths point at.
#  - The per-config compile flags and the PONY_BUILD_CONFIG / DEBUG / NDEBUG /
#    definitions are gated on $<CONFIG:Debug>/$<CONFIG:Release>.
#    A name CMake doesn't recognize matches neither, so those definitions are
#    dropped and the runtime fails to compile ("PONY_BUILD_CONFIG undeclared")
#    partway through, far from the cause.
# Placed after the PonyUses include so the BSD reject probes (which configure
# without a build type) hit that validation first, not this one.
get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_multi_config)
    # On a multi-config generator the configuration is chosen at build time and
    # CMAKE_BUILD_TYPE is empty, so constrain the set on offer instead.
    set(CMAKE_CONFIGURATION_TYPES "debug;release" CACHE STRING
        "ponyc build configurations" FORCE)
elseif(NOT CMAKE_BUILD_TYPE)
    message(FATAL_ERROR
        "CMAKE_BUILD_TYPE is not set. ponyc builds as \"debug\" or \"release\". "
        "Use a preset (cmake --preset release) or set it directly "
        "(-DCMAKE_BUILD_TYPE=release).")
elseif(NOT CMAKE_BUILD_TYPE STREQUAL "debug" AND NOT CMAKE_BUILD_TYPE STREQUAL "release")
    message(FATAL_ERROR
        "CMAKE_BUILD_TYPE must be \"debug\" or \"release\", not \"${CMAKE_BUILD_TYPE}\". "
        "Use a preset (cmake --preset release) or set it directly "
        "(-DCMAKE_BUILD_TYPE=release).")
endif()

# We require LLVM, Google Test and Google Benchmark
if(PONY_CROSS_LIBPONYRT)
    # The runtime doesn't use LLVM, but --ponyversion prints its version. A build
    # of only the runtime can run without the LLVM libs, and then it's blank.
    foreach(_lib lib lib64)
        include("${CMAKE_SOURCE_DIR}/build/libs/${_lib}/cmake/llvm/LLVMConfigVersion.cmake"
            OPTIONAL RESULT_VARIABLE _llvm_version_file)
        if(_llvm_version_file)
            set(LLVM_VERSION "${PACKAGE_VERSION}")
            break()
        endif()
    endforeach()
else()
    find_package(LLVM REQUIRED CONFIG PATHS "build/libs/lib/cmake/llvm" "build/libs/lib64/cmake/llvm" NO_DEFAULT_PATH)

    if(PONY_USE_LTO AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT MSVC
       AND CMAKE_C_COMPILER_ID MATCHES "Clang" AND LLVM_TOOLS_BINARY_DIR)
        set(_pony_llvm_ar "${LLVM_TOOLS_BINARY_DIR}/llvm-ar")
        set(_pony_llvm_ranlib "${LLVM_TOOLS_BINARY_DIR}/llvm-ranlib")
        if(EXISTS "${_pony_llvm_ar}" AND EXISTS "${_pony_llvm_ranlib}")
            foreach(_lang C CXX)
                set(CMAKE_${_lang}_COMPILER_AR "${_pony_llvm_ar}")
                set(CMAKE_${_lang}_COMPILER_AR
                    "${_pony_llvm_ar}" CACHE FILEPATH
                    "LLVM archiver from vendored build" FORCE)
                set(CMAKE_${_lang}_COMPILER_RANLIB "${_pony_llvm_ranlib}")
                set(CMAKE_${_lang}_COMPILER_RANLIB
                    "${_pony_llvm_ranlib}" CACHE FILEPATH
                    "LLVM ranlib from vendored build" FORCE)
                set(CMAKE_${_lang}_ARCHIVE_CREATE_IPO
                    "\"${_pony_llvm_ar}\" qc <TARGET> <LINK_FLAGS> <OBJECTS>")
                set(CMAKE_${_lang}_ARCHIVE_APPEND_IPO
                    "\"${_pony_llvm_ar}\" q <TARGET> <LINK_FLAGS> <OBJECTS>")
                set(CMAKE_${_lang}_ARCHIVE_FINISH_IPO
                    "\"${_pony_llvm_ranlib}\" <TARGET>")
            endforeach()
        endif()
    endif()

    find_package(LLD REQUIRED CONFIG PATHS "build/libs/lib/cmake/lld" "build/libs/lib64/cmake/lld" NO_DEFAULT_PATH)
    find_package(Clang REQUIRED CONFIG PATHS "build/libs/lib/cmake/clang" "build/libs/lib64/cmake/clang" NO_DEFAULT_PATH)
    find_package(GTest REQUIRED CONFIG PATHS "build/libs/lib/cmake/GTest" "build/libs/lib64/cmake/GTest" NO_DEFAULT_PATH)
    find_package(benchmark REQUIRED CONFIG PATHS "build/libs/lib/cmake/benchmark" "build/libs/lib64/cmake/benchmark" NO_DEFAULT_PATH)
    # Detect SSL for the stdlib net package (requires -Dopenssl_3.0.x etc.)
    # On macOS, Homebrew installs SSL as keg-only (not symlinked into the
    # standard prefix), so find_package won't find it without a hint.  Check
    # the well-known Homebrew paths when the caller hasn't set one.
    if(APPLE AND NOT OPENSSL_ROOT_DIR)
        foreach(_brew_prefix /opt/homebrew /usr/local)
            foreach(_ssl_name libressl openssl@3)
                if(IS_DIRECTORY "${_brew_prefix}/opt/${_ssl_name}")
                    set(OPENSSL_ROOT_DIR "${_brew_prefix}/opt/${_ssl_name}")
                    break()
                endif()
            endforeach()
            if(OPENSSL_ROOT_DIR)
                break()
            endif()
        endforeach()
    endif()
    find_package(OpenSSL QUIET)
    if(OPENSSL_FOUND)
        # On MSVC, reject a mingw OpenSSL (.a files) — it can't link with the MSVC
        # toolchain and its headers steer detection to the wrong SSL variant.
        if(MSVC AND OPENSSL_SSL_LIBRARY MATCHES "\\.a$")
            message(FATAL_ERROR
                "Found a mingw OpenSSL at ${OPENSSL_SSL_LIBRARY} which is not "
                "compatible with the MSVC toolchain. Set OPENSSL_ROOT_DIR to an "
                "MSVC-compatible OpenSSL or LibreSSL installation, e.g.:\n"
                "  cmake -DOPENSSL_ROOT_DIR=C:/libressl --preset windows-x86-64")
        endif()

        # LibreSSL ships OpenSSL-compatible headers but defines LIBRESSL_VERSION_NUMBER.
        # Check for it to distinguish LibreSSL from OpenSSL.
        include(CheckSymbolExists)
        set(CMAKE_REQUIRED_INCLUDES "${OPENSSL_INCLUDE_DIR}")
        check_symbol_exists(LIBRESSL_VERSION_NUMBER "openssl/opensslv.h" _IS_LIBRESSL)
        unset(CMAKE_REQUIRED_INCLUDES)

        if(_IS_LIBRESSL)
            set(PONY_SSL_FLAG "-Dlibressl")
        elseif(OPENSSL_VERSION VERSION_GREATER_EQUAL "4.0.0")
            set(PONY_SSL_FLAG "-Dopenssl_4.0.x")
        elseif(OPENSSL_VERSION VERSION_GREATER_EQUAL "3.0.0")
            set(PONY_SSL_FLAG "-Dopenssl_3.0.x")
        elseif(OPENSSL_VERSION VERSION_GREATER_EQUAL "1.1.0")
            set(PONY_SSL_FLAG "-Dopenssl_1.1.x")
        else()
            message(FATAL_ERROR "Unknown OpenSSL version ${OPENSSL_VERSION}; the net package requires OpenSSL 1.1.x/3.0.x/4.0.x or LibreSSL")
        endif()
        if(PONY_SSL_FLAG)
            message(STATUS "SSL for stdlib net: ${PONY_SSL_FLAG} (${OPENSSL_VERSION})")
        endif()
        # Also record the flag in CMakeCache.txt, for scripts that compile
        # stdlib packages outside ctest (cross-test.sh, pr.yml, and the
        # stress-test orchestrators).
        set(PONY_SSL_FLAG "${PONY_SSL_FLAG}" CACHE INTERNAL
            "SSL -D flag for compiling the stdlib net package")
        # Directory containing the SSL/crypto libraries, which programs that
        # use the net package pass as --path so ponyc's linker can find them.
        get_filename_component(PONY_SSL_LIB_DIR "${OPENSSL_SSL_LIBRARY}" DIRECTORY)
    else()
        message(FATAL_ERROR "OpenSSL not found; the net package requires OpenSSL 1.1.x/3.0.x/4.0.x or LibreSSL (install the dev package for your distro — see BUILD.md)")
    endif()

    # The SSL implementation that the tools use (pony-dep). macOS has none that
    # a program can link with, and a tool linked with Homebrew's only runs where
    # Homebrew has installed it. So on macOS the tools link with the static
    # libraries in lib/libressl, which the "Update vendored LibreSSL" workflow
    # builds.
    set(PONY_TOOLS_SSL_FLAG "${PONY_SSL_FLAG}")
    set(PONY_TOOLS_SSL_LIB_DIR "${PONY_SSL_LIB_DIR}")
    if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
        set(PONY_TOOLS_SSL_FLAG "-Dlibressl")
        if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
            set(PONY_TOOLS_SSL_LIB_DIR "${CMAKE_SOURCE_DIR}/lib/libressl/darwin-arm64")
        else()
            set(PONY_TOOLS_SSL_LIB_DIR "${CMAKE_SOURCE_DIR}/lib/libressl/darwin-x86-64")
        endif()
    endif()
endif()

# Uses
#
# PONY_RUNTIME_DEFINES collects the -D flags that the use= directives add.
# add_compile_options() applies them to the normal (object-code) build; the
# bitcode build (src/libponyrt/CMakeLists.txt) constructs its own clang
# command and reads this variable to stay in sync.
set(PONY_RUNTIME_DEFINES "")

if(PONY_USE_VALGRIND)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-valgrind")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_VALGRIND)
endif()

if(PONY_USE_THREAD_SANITIZER)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-thread_sanitizer")
    list(APPEND PONY_SANITIZERS_ENABLED "thread")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_THREAD_SANITIZER)
endif()

if(PONY_USE_ADDRESS_SANITIZER)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-address_sanitizer")
    list(APPEND PONY_SANITIZERS_ENABLED "address")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_ADDRESS_SANITIZER)
    add_link_options(-DUSE_ADDRESS_SANITIZER)

    # Keep in step with the ASAN_OPTIONS table in BUILD.md's sanitizers section,
    # which gives the reason for each option. If they differ, BUILD.md tells
    # users to set different options from the ones the build uses.
    if(APPLE OR (CMAKE_SYSTEM_NAME STREQUAL "FreeBSD"))
        set(PONY_ASAN_DEFAULT_OPTIONS "detect_leaks=0:detect_container_overflow=0")
    else()
        set(PONY_ASAN_DEFAULT_OPTIONS "detect_leaks=0")
    endif()
endif()

if(PONY_USE_UNDEFINED_BEHAVIOR_SANITIZER)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-undefined_behavior_sanitizer")
    list(APPEND PONY_SANITIZERS_ENABLED "undefined")
endif()

if(PONY_SANITIZERS_ENABLED)
    list(JOIN PONY_SANITIZERS_ENABLED "," PONY_SANITIZERS_VALUE)
    list(APPEND PONY_RUNTIME_DEFINES -DPONY_SANITIZER=\"${PONY_SANITIZERS_VALUE}\")
    add_compile_options(-fsanitize=${PONY_SANITIZERS_VALUE})
    add_link_options(-fsanitize=${PONY_SANITIZERS_VALUE} -DPONY_SANITIZER=\"${PONY_SANITIZERS_VALUE}\")
endif()

if(PONY_USE_COVERAGE)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-coverage")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        add_compile_options(-O0 -fprofile-instr-generate -fcoverage-mapping)
        add_link_options(-fprofile-instr-generate -fcoverage-mapping)
    else()
        add_compile_options(-O0 -fprofile-arcs -ftest-coverage)
        add_link_options(-fprofile-arcs)
    endif()
endif()

if(PONY_USE_RUNTIMESTATS)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-runtimestats")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_RUNTIMESTATS)
endif()

if(PONY_USE_SYSTEMATIC_TESTING)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-systematic_testing")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_SYSTEMATIC_TESTING)
endif()

if(PONY_USE_RUNTIMESTATS_MESSAGES)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-runtimestats_messages")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_RUNTIMESTATS -DUSE_RUNTIMESTATS_MESSAGES)
endif()

if(PONY_USE_POOL_MEMALIGN)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-pool_memalign")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_POOL_MEMALIGN)
endif()

if(PONY_USE_REACH_INSTRUMENT)
    set(PONY_OUTPUT_SUFFIX "${PONY_OUTPUT_SUFFIX}-reach_instrument")
    list(APPEND PONY_RUNTIME_DEFINES -DUSE_REACH_INSTRUMENT)
endif()

# Keep the runtime's asserts -- pony_assert and the arena allocator's integrity
# checks -- compiled in even in a release build, where NDEBUG would otherwise
# drop them (see src/common/ponyassert.h). Not a use= directive; an internal
# knob the weekly checks flip with -DPONY_ALWAYS_ASSERT=ON to run the arena's
# checks against optimized code.
if(PONY_ALWAYS_ASSERT)
    list(APPEND PONY_RUNTIME_DEFINES -DPONY_ALWAYS_ASSERT)
endif()

add_compile_options(${PONY_RUNTIME_DEFINES})

# Build runtime bitcode (libponyrt.bc) by default on clang. ponyc merges this
# into the program's IR before optimisation, enabling cross-module
# interprocedural optimisation between Pony code and the runtime.
if(NOT DEFINED PONY_RUNTIME_BITCODE)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
        set(PONY_RUNTIME_BITCODE ON)
    else()
        set(PONY_RUNTIME_BITCODE OFF)
    endif()
endif()

# The build's output directory, a sibling of the CMake binary directory. CMake
# places the executables via CMAKE_RUNTIME_OUTPUT_DIRECTORY, set here from
# PONY_OUTPUT_DIR; the static libraries and other artifacts are copied into the
# same directory by POST_BUILD commands, and install() reads it. One definition
# keeps all of those pointing at the same place.
#
# The depth matters: a ponyc-compiler run out of the build tree finds the
# standard library by adding ../../packages to its own executable's path (see
# add_pony_installation_dir in src/libponyc/pkg/package.c), so
# build/<config>/ponyc-compiler sits two directories below the source root.
#
# Both names hold a $<CONFIG> generator expression, usable only where CMake
# evaluates one (add_custom_command, add_test, target properties, install()); a
# configure-time file() or if(EXISTS) on either gets the literal "$<CONFIG>".
set(PONY_OUTPUT_DIR "${CMAKE_BINARY_DIR}/../$<CONFIG>${PONY_OUTPUT_SUFFIX}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PONY_OUTPUT_DIR}")

# Libs are now always built in release mode.
set(PONY_LLVM_BUILD_MODE "1")

if(NOT DEFINED PONY_ARCH)
    set(PONY_ARCH "native")
endif()

# Driver link-fragment capture (used by sanitizer and coverage builds).
#
# Some build options instrument libponyrt's C code so that every executable
# ponyc links references a runtime library the compiler driver would normally
# pull in: the sanitizer runtime for -fsanitize=, or libgcov (__gcov_init etc.)
# for gcc's -fprofile-arcs. ponyc links natively via embedded LLD, which does
# NOT go through the driver, so it cannot rely on those flags to pull the
# runtime in. Instead we ask the driver, at configure time, for the exact link
# fragment it emits for the flag and embed it as a generated header the embedded
# linker splices in (genexe.cc).
#
# Asking the driver (rather than locating the runtime libraries ourselves)
# avoids re-implementing its per-compiler library selection and wrapping rules,
# and avoids depending on a compiler's runtime-directory layout: the driver
# emits whatever paths and flags are correct for itself. A fragment's library
# paths may be absolute on the build machine, which is fine: such a ponyc is a
# developer/CI artifact that runs where it was built. The splice is gated on
# !is_cross_compiling (see genexe.cc).
#
# The capture is the same algorithm for every flag (probe the driver with and
# without the flag via -###, then take the ordered set difference); only the
# flag, the sanity-check pattern, and the output names vary. It lives in one
# function so a fix to the (subtle) supersequence diff covers every caller.

# Extract the linker subcommand's arguments from a compiler "-###" stderr dump.
# The link subcommand is the line naming the probe object (clang emits a direct
# ld line, gcc a collect2 line; both name the object). Tokenize it respecting
# shell quoting via separate_arguments — clang double-quotes every token, gcc
# leaves most bare, and separate_arguments handles both. Drop volatile tokens:
# gcc's LTO plugin injects "-plugin-opt=-fresolution=<tmp>.res" with a fresh
# temp path on every invocation, which otherwise differs between the baseline
# and flagged probe runs and desyncs the ordered diff below.
function(_pony_driver_link_tokens raw marker outvar)
    string(REGEX MATCH "[^\n]*${marker}[^\n]*" _line "${raw}")
    separate_arguments(_toks UNIX_COMMAND "${_line}")
    set(_out "")
    foreach(_t IN LISTS _toks)
        if(NOT _t MATCHES "fresolution=" AND NOT _t MATCHES "\\.res$")
            list(APPEND _out "${_t}")
        endif()
    endforeach()
    set(${outvar} "${_out}" PARENT_SCOPE)
endfunction()

# Capture the link fragment the driver inserts for `flag` and write it as a
# generated C header. Args:
#   flag         - the compiler flag to probe (e.g. -fsanitize=address,undefined
#                  or -fprofile-arcs).
#   sanity_regex - a regex the captured fragment must match, else FATAL_ERROR
#                  (guards against the extraction silently producing nothing).
#   header_name  - output header filename, written under pony_generated/.
#   sym_prefix   - C symbol prefix: emits ${sym_prefix}_LINK_ARGS[] and
#                  ${sym_prefix}_LINK_ARGS_COUNT.
#   what         - short noun for diagnostics (e.g. "sanitizer", "coverage").
function(_pony_capture_driver_link_fragment flag sanity_regex header_name sym_prefix what)
    # Scratch files are named from `what` (a lowercase, regex/path-safe noun),
    # not `sym_prefix` (a C identifier), so the names stay clean and distinct
    # per caller (pony_sanitizer_probe.* vs pony_coverage_probe.*).
    set(_probe_c "${CMAKE_BINARY_DIR}/pony_${what}_probe.c")
    set(_probe_o "${CMAKE_BINARY_DIR}/pony_${what}_probe.o")
    set(_probe_bin "${CMAKE_BINARY_DIR}/pony_${what}_probe.bin")
    # The marker is matched as a regex in _pony_driver_link_tokens; escape the
    # '.' before the extension so it matches literally (as the old hardcoded
    # pattern did). `what` itself contains no regex metacharacters.
    get_filename_component(_marker "${_probe_o}" NAME)
    string(REPLACE "." "\\." _marker "${_marker}")
    file(WRITE "${_probe_c}" "int main(void){return 0;}\n")

    # -### prints the link command without running it, but only for an input
    # that exists, so compile a real (uninstrumented) object first. No -march or
    # other arch flag is passed to any probe: the runtime the driver selects
    # depends on the target (the driver's default target == this native host,
    # which is what we link for), not on -march, so an arch flag would only add
    # an unrelated way for the probe to fail.
    execute_process(
        COMMAND ${CMAKE_C_COMPILER} -c ${_probe_c} -o ${_probe_o}
        RESULT_VARIABLE _probe_rc
        OUTPUT_QUIET ERROR_QUIET)
    if(NOT _probe_rc EQUAL 0)
        message(FATAL_ERROR "${what} link capture: failed to compile probe object")
    endif()

    # Capture the driver's link line with and without the flag. -### writes the
    # subcommands to stderr. Check the exit codes: if the driver can't emit a
    # link line at all (e.g. an unrecognized flag value), fail here with the real
    # cause rather than letting it surface downstream as a confusing "not a
    # supersequence" error. (A mutually-exclusive combo like -fsanitize=
    # thread,address is accepted by -### but rejected later when libponyrt
    # compiles with those flags, so it fails loudly there - not caught here.)
    execute_process(
        COMMAND ${CMAKE_C_COMPILER} "-###" ${_probe_o} -o ${_probe_bin}
        RESULT_VARIABLE _baseline_rc
        ERROR_VARIABLE _baseline_raw OUTPUT_QUIET)
    execute_process(
        COMMAND ${CMAKE_C_COMPILER} ${flag} "-###" ${_probe_o} -o ${_probe_bin}
        RESULT_VARIABLE _flagged_rc
        ERROR_VARIABLE _flagged_raw OUTPUT_QUIET)
    if(NOT _baseline_rc EQUAL 0 OR NOT _flagged_rc EQUAL 0)
        message(FATAL_ERROR
            "${what} link capture: ${CMAKE_C_COMPILER} failed to emit a link "
            "line for ${flag} (-### exited non-zero)")
    endif()

    _pony_driver_link_tokens("${_baseline_raw}" "${_marker}" _base_toks)
    _pony_driver_link_tokens("${_flagged_raw}" "${_marker}" _flag_toks)

    # Ordered diff. The flagged link line is a supersequence of the baseline (the
    # flag only inserts arguments, never removes or reorders existing ones, once
    # the volatile LTO token is filtered out). A two-pointer scan over the
    # flagged tokens, advancing the baseline pointer on each match, collects
    # exactly the inserted arguments in driver order (e.g. for sanitizers clang's
    # whole-archive/clang_rt/--dynamic-list block, or gcc's libasan_preinit.o +
    # -lasan/-lubsan; for coverage gcc's -lgcov). Nothing is hardcoded. If the
    # baseline is not fully consumed in order the supersequence assumption is
    # violated (a new volatile token, or a driver that reorders existing args);
    # we stop with a clear error rather than emit a fragment we can't trust.
    list(LENGTH _base_toks _base_len)
    set(_j 0)
    set(_fragment "")
    foreach(_t IN LISTS _flag_toks)
        set(_matched FALSE)
        if(_j LESS _base_len)
            list(GET _base_toks ${_j} _bt)
            if(_t STREQUAL _bt)
                math(EXPR _j "${_j} + 1")
                set(_matched TRUE)
            endif()
        endif()
        if(NOT _matched)
            list(APPEND _fragment "${_t}")
        endif()
    endforeach()

    if(NOT _j EQUAL _base_len)
        message(FATAL_ERROR
            "${what} link capture: the ${flag} link line is not a "
            "supersequence of the baseline after filtering volatile tokens "
            "(a new non-deterministic token, or a driver that reorders existing "
            "arguments). See discussion ponylang/ponyc#5399.")
    endif()

    # Sanity: the captured fragment must reference the expected runtime, or the
    # extraction silently produced nothing useful (e.g. for sanitizers clang's
    # libclang_rt.* / gcc's -lasan; for coverage gcc's -lgcov).
    string(REGEX MATCH "${sanity_regex}" _has_rt "${_fragment}")
    if(_has_rt STREQUAL "")
        message(FATAL_ERROR
            "${what} link capture: no expected runtime (matching '${sanity_regex}') "
            "found in the captured fragment for ${flag}")
    endif()

    # Emit each token as a C string literal, escaping backslash then quote so a
    # toolchain path containing either can't break out of the literal. (Linux
    # toolchain paths don't normally contain these, but a malformed header is a
    # confusing failure mode worth closing off.)
    set(_array "")
    foreach(_a IN LISTS _fragment)
        string(REPLACE "\\" "\\\\" _a_esc "${_a}")
        string(REPLACE "\"" "\\\"" _a_esc "${_a_esc}")
        string(APPEND _array "  \"${_a_esc}\",\n")
    endforeach()

    set(_gen_dir "${CMAKE_BINARY_DIR}/pony_generated")
    file(MAKE_DIRECTORY "${_gen_dir}")
    file(WRITE "${_gen_dir}/${header_name}"
"// Generated by CMake (top-level CMakeLists.txt). Do not edit. The ${what}\n"
"// runtime link fragment captured from the compiler driver for ${flag}.\n"
"#pragma once\n"
"#include <stddef.h>\n"
"static const char* const ${sym_prefix}_LINK_ARGS[] = {\n${_array}};\n"
"static const size_t ${sym_prefix}_LINK_ARGS_COUNT =\n"
"  sizeof(${sym_prefix}_LINK_ARGS) / sizeof(${sym_prefix}_LINK_ARGS[0]);\n")
    message("-- Captured ${what} link fragment for ${flag}")

    # The probe scratch files have served their purpose at configure time.
    file(REMOVE "${_probe_c}" "${_probe_o}" "${_probe_bin}")
endfunction()

# Sanitizer build: ponyc links references the sanitizer runtime (__asan_* etc.).
# The driver fragment differs per compiler — clang emits whole-archived clang_rt
# static archives + --dynamic-list, gcc a libasan_preinit.o + shared
# -lasan/-lubsan, Apple clang the clang_rt dylib by absolute path + -rpath (and
# folds UBSan into ASan). Native Linux, FreeBSD, and macOS sanitizer builds
# consume this (see genexe.cc); DragonFly/OpenBSD sanitizer builds are rejected
# at configure time. The splice lives in genexe.cc under
# #if defined(PONY_SANITIZER).
if(PONY_SANITIZERS_ENABLED)
    _pony_capture_driver_link_fragment(
        "-fsanitize=${PONY_SANITIZERS_VALUE}"
        "asan|ubsan|tsan"
        "sanitizer_link_args.h"
        "PONY_SANITIZER"
        "sanitizer")
endif()

# Coverage build with gcc: -fprofile-arcs instruments libponyrt's C objects with
# gcov constructors that reference __gcov_init/__gcov_exit from gcc's libgcov, so
# every Pony program ponyc links needs libgcov (issue #5434). Capture the
# driver's coverage fragment (just -lgcov) and splice it in genexe.cc under
# #if defined(PONY_COVERAGE). Only real gcc needs this: -lgcov is gcc's coverage
# runtime specifically. clang's -fprofile-instr-generate (the PONY_USE_COVERAGE
# clang branch above) links fine without a splice, and a non-GNU compiler that
# takes the -fprofile-arcs instrumentation branch instead — e.g. Apple clang on
# macOS, which CMake reports as "AppleClang" — emits its own profile runtime
# (clang_rt.profile), NOT libgcov, so -lgcov would be wrong for it. Gating on
# CMAKE_C_COMPILER_ID == GNU restricts the capture to gcc, where libgcov is the
# correct runtime (the instrumented code needing it is libponyrt's C). Since
# PONY_COVERAGE is defined only here, no other compiler or platform pulls in the
# spliced fragment.
if(PONY_USE_COVERAGE AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    _pony_capture_driver_link_fragment(
        "-fprofile-arcs"
        "gcov"
        "coverage_link_args.h"
        "PONY_COVERAGE"
        "coverage")
    # -DPONY_COVERAGE gates the genexe.cc include + splice; it is a compile-time
    # preprocessor define with no link-time meaning, so it goes on compile
    # options only (unlike the sanitizer block's -fsanitize=, which the linker
    # genuinely needs).
    add_compile_options(-DPONY_COVERAGE)
endif()

if(DEFINED PONY_CPU AND NOT PONY_CPU STREQUAL "")
    set(PONY_CPU_FLAG --cpu ${PONY_CPU})
else()
    set(PONY_CPU_FLAG "")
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

# LLVM component setup
if(NOT PONY_CROSS_LIBPONYRT)
    set(LLVM_COMPONENTS
        core
        demangle
        objcarcopts
        orcjit
    )

    list (FIND LLVM_TARGETS_TO_BUILD "AArch64" _index)
    if (${_index} GREATER -1)
        list(APPEND
            LLVM_COMPONENTS
            aarch64asmparser
            aarch64codegen
            aarch64desc
            aarch64info
        )
    endif()

    list (FIND LLVM_TARGETS_TO_BUILD "ARM" _index)
    if (${_index} GREATER -1)
        list(APPEND
            LLVM_COMPONENTS
            armasmparser
            armcodegen
            armdesc
            arminfo
        )
    endif()

    list (FIND LLVM_TARGETS_TO_BUILD "WebAssembly" _index)
    if (${_index} GREATER -1)
        list(APPEND
            LLVM_COMPONENTS
            webassemblyasmparser
            webassemblycodegen
            webassemblydesc
            webassemblyinfo
        )
    endif()

    list (FIND LLVM_TARGETS_TO_BUILD "X86" _index)
    if (${_index} GREATER -1)
        list(APPEND
            LLVM_COMPONENTS
            x86asmparser
            x86codegen
            x86desc
            x86info
        )
    endif()

    list (FIND LLVM_TARGETS_TO_BUILD "RISCV" _index)
    if (${_index} GREATER -1)
        list(APPEND
            LLVM_COMPONENTS
            riscvasmparser
            riscvcodegen
            riscvdesc
            riscvinfo
        )
    endif()

    llvm_map_components_to_libnames(PONYC_LLVM_LIBS ${LLVM_COMPONENTS})
    # message("PONYC_LLVM_LIBS: ${PONYC_LLVM_LIBS}")

    set(PONYC_LLD_LIBS lldELF lldMachO lldCOFF lldWasm lldMinGW lldCommon)

    # Imported targets exported by ClangConfig.cmake (found above). Each target
    # carries its transitive clang/LLVM dependencies, so this list only needs
    # the components gencshim uses directly: the frontend driving an in-process
    # compile (CompilerInstance/CompilerInvocation) and object emission
    # (EmitObjAction), plus the layers they sit on.
    set(PONYC_CLANG_LIBS
        clangFrontend
        clangCodeGen
        clangDriver
        clangParse
        clangSema
        clangAnalysis
        clangAST
        clangLex
        clangBasic
        clangSerialization
        clangEdit
        clangSupport
    )

    set(PONYC_SELFHOSTED_TOOL_PATH_ARGS "")

    if(NOT MSVC)
        find_package(ZLIB REQUIRED)
        set(PONYC_EXTRA_LIBS ZLIB::ZLIB)

        # Self-hosted Pony tools use `use "lib:z"` via pony_compiler. Pass the
        # resolved zlib libdir so embedded LLD can find non-system installs.
        foreach(PONYC_ZLIB_LIBRARY IN LISTS ZLIB_LIBRARIES)
            if(IS_ABSOLUTE "${PONYC_ZLIB_LIBRARY}")
                get_filename_component(PONYC_ZLIB_LIBRARY_DIR "${PONYC_ZLIB_LIBRARY}" DIRECTORY)
                list(APPEND PONYC_SELFHOSTED_TOOL_PATH_ARGS "--path" "${PONYC_ZLIB_LIBRARY_DIR}")
                break()
            endif()
        endforeach()
    endif()
endif()

# Build-time version header — recomputed on every build so the git hash and
# VERSION file stay current without a manual reconfigure.  The generated
# pony_version.h defines PONY_VERSION and PONY_VERSION_STR; source files that
# need them include it directly.
set(_version_header "${CMAKE_BINARY_DIR}/pony_generated/pony_version.h")
set(_version_override "")
if(_ponyc_version_overridden)
    set(_version_override "${PONYC_VERSION}")
endif()

add_custom_target(pony_version ALL
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
        -DOUTPUT_FILE=${_version_header}
        -DTEMPLATE_FILE=${CMAKE_SOURCE_DIR}/cmake/pony_version.h.in
        -DLLVM_VERSION=${LLVM_VERSION}
        -DCMAKE_C_COMPILER_ID=${CMAKE_C_COMPILER_ID}
        -DCMAKE_C_COMPILER_VERSION=${CMAKE_C_COMPILER_VERSION}
        -DCOMPILER_ARCH=${_compiler_arch}
        -DOVERRIDE_VERSION=${_version_override}
        -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake
    COMMENT "Refreshing pony_version.h"
)

# The linker script ponyc writes for each ELF link, embedded as a C string.
set(PONY_SECTIONS_LINKER_SCRIPT "${CMAKE_SOURCE_DIR}/src/libponyrt/gc/pony_sections.ld")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PONY_SECTIONS_LINKER_SCRIPT}")
file(READ "${PONY_SECTIONS_LINKER_SCRIPT}" _pony_sections_script)
string(REPLACE "\\" "\\\\" _pony_sections_script "${_pony_sections_script}")
string(REPLACE "\"" "\\\"" _pony_sections_script "${_pony_sections_script}")
string(REPLACE "\n" "\\n\"\n  \"" _pony_sections_script "${_pony_sections_script}")
file(WRITE "${CMAKE_BINARY_DIR}/pony_generated/pony_sections_ld.h.tmp"
"// Generated by CMake from src/libponyrt/gc/pony_sections.ld. Do not edit.\n"
"#pragma once\n"
"static const char PONY_SECTIONS_LINKER_SCRIPT[] =\n  \"${_pony_sections_script}\";\n")
configure_file("${CMAKE_BINARY_DIR}/pony_generated/pony_sections_ld.h.tmp"
    "${CMAKE_BINARY_DIR}/pony_generated/pony_sections_ld.h" COPYONLY)

# Required definitions.  We use these generators so that the defines are correct for both *nix (where the config applies at configuration time) and Windows (where the config applies at build time).
add_compile_definitions(
    BUILD_COMPILER="${CMAKE_C_COMPILER_VERSION}"
    _FILE_OFFSET_BITS=64
    __STDC_CONSTANT_MACROS
    __STDC_FORMAT_MACROS
    __STDC_LIMIT_MACROS
    LLVM_BUILD_MODE=${PONY_LLVM_BUILD_MODE}
    LLVM_VERSION="${LLVM_VERSION}"
    PONY_COMPILER="${CMAKE_C_COMPILER}"
    PONY_ARCH="${PONY_ARCH}"
    PONY_DEFAULT_PIC=true
    $<$<CONFIG:Debug>:PONY_BUILD_CONFIG="debug">
    $<$<CONFIG:Release>:PONY_BUILD_CONFIG="release">
    PONY_USE_BIGINT
    $<$<CONFIG:Debug>:DEBUG>
    $<$<CONFIG:Release>:NDEBUG>
    PONY_OSX_PLATFORM=${PONY_OSX_PLATFORM}
)

include(CheckIPOSupported)
if(PONY_SANITIZERS_ENABLED)
    # Sanitizers change which template instantiations get emitted, surfacing
    # weak-comdat resolution bugs in ld.bfd's ThinLTO plugin. Skip LTO for
    # sanitizer builds; they test correctness, not optimized codegen.
    message("Sanitizers enabled — skipping IPO/LTO")
elseif(PONY_USE_LTO AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
        # cl.exe's /GL produces LTCG bitcode that lld-link can't read;
        # use the ClangCL toolset for LTO on Windows.
    elseif(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        # GCC LTO produces GIMPLE objects. ponyc links Pony programs with
        # the embedded ld.lld, which cannot read GIMPLE, so every static
        # library the linker consumes (libponyrt, libponyc, …) must contain
        # native objects. Disabling LTO globally is simpler and safer than
        # exempting targets one by one.
    elseif(_pony_llvm_ar)
        set(_ipo_supported YES)
    else()
        check_ipo_supported(RESULT _ipo_supported OUTPUT error)
    endif()
endif()

if(_ipo_supported)
    message("Configuring with IPO/LTO")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION TRUE)
    add_compile_definitions(PONY_USE_LTO)
    if(APPLE)
        add_compile_options(-fno-stack-check)
    endif()
endif()

if(MSVC)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)

    # Disable some warnings for Windows, and compile Debug builds with the regular CRT.
    # /MP lets cl.exe compile the many source files within a single project (e.g.
    # libponyc) concurrently; without it MSBuild's project-level --parallel only
    # parallelizes across projects, leaving big single-target compiles serial.
    add_compile_options(
        /wd4142
        /wd4996
        $<$<CONFIG:Debug>:/MD>
        /WX
        /EHa
        /MP
    )
    add_compile_definitions(
        _MBCS
        _CRT_SECURE_NO_WARNINGS
        $<$<CONFIG:Debug>:_ITERATOR_DEBUG_LEVEL=0>
    )

    # The runtime and compiler .c files are compiled as C++ on Windows
    # (LANGUAGE CXX in libponyrt/libponyc CMakeLists) for correct symbol
    # linkage.  clang-cl warns about valid C patterns that C++ is stricter
    # about; cl.exe accepted them silently.
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        add_compile_options(
            -Wno-writable-strings
            -Wno-microsoft-cast
        )

        # On arm64, a tbz or tbnz instruction reaches 32 KB. clang rewrites
        # one whose target is farther away, but it measures the distance
        # before it adds nops for /EHa. A target just inside the reach can
        # then end up outside it, and the build stops with "fixup value out
        # of range". Halving the reach that clang assumes (13 bits, not 14)
        # leaves room for the nops. With LTO, lld-link generates the code, so
        # it needs the option too. A clang that includes
        # https://github.com/llvm/llvm-project/pull/219275 adds no nops on
        # arm64 and doesn't need the option.
        if(_compiler_arch STREQUAL "ARM64")
            add_compile_options("SHELL:-mllvm -aarch64-tbz-offset-bits=13")
            if(_ipo_supported)
                add_link_options(/mllvm:-aarch64-tbz-offset-bits=13)
            endif()
        endif()
    endif()
else()
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -Werror -Wconversion -Wno-sign-conversion -Wextra -Wall ${PONY_PIC_FLAG} -fexceptions")
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-unknown-warning-option")
    endif()
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=gnu++11 -Werror -fno-rtti ${PONY_PIC_FLAG} -fexceptions")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wunused-function")
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # GCC prints a note for each struct whose layout an earlier GCC
        # version changed. A note is not a warning, so -Werror does not stop
        # on it.
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-psabi")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-psabi")
    endif()
    add_link_options(-rdynamic)
endif()

if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -stdlib=libc++")
endif()

if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "DragonFly")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -L/usr/local/cxx_atomics")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -isystem /usr/local/cxx_atomics")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -isystem /usr/local/cxx_atomics")
endif()

set(CMAKE_STATIC_LIBRARY_PREFIX "")

# Install layout. Everything ponyc needs lands in a versioned directory so
# several ponyc versions can coexist under one prefix. Runtime and compiler libs
# go where package.c looks for them relative to the ponyc binary (package.c
# ~752-772): ../lib/<arch> on Unix, flat ../lib on Windows. The Unix arch subdir
# is what carries the configure-time arch into `cmake --install` -- the fix for
# #3898 -- since one PONY_ARCH cache variable drives both the compile define
# package.c reads and this destination, so the two can't disagree. Stable entry
# points in <prefix>/bin (and <prefix>/lib) point at the active version: symlinks
# on Unix, a shim on Windows.
set(PONY_VERSIONED_DIR "lib/pony/${PONYC_VERSION}")
if(WIN32)
    set(PONY_INSTALL_LIBDIR "${PONY_VERSIONED_DIR}/lib")
else()
    set(PONY_INSTALL_LIBDIR "${PONY_VERSIONED_DIR}/lib/${PONY_ARCH}")
endif()
option(PONY_INSTALL_SYMLINKS
    "Create <prefix>/bin and <prefix>/lib links to the versioned install" ON)
option(PONY_TOOLS_IN_DEFAULT_BUILD
    "Build the tools, such as pony-lint, in the default build. cmake --install needs them." ON)

# The target the runtime is built for. The runtime bitcode is compiled for it.
# libponyc gets it as PONY_OWN_RUNTIME_TRIPLE, so ponyc doesn't link its own
# runtime for a program built for another target. ponyc also compares a
# --triple target with it (is_cross_build in genopt.cc), so it must name the
# runtime's C library, or --triple for the host's own target is a cross
# build. A CMAKE_C_COMPILER_TARGET value is recorded as given, so it must name
# the C library itself. MSVC builds without runtime bitcode record none.
if(CMAKE_C_COMPILER_TARGET)
    set(PONY_RUNTIME_TRIPLE ${CMAKE_C_COMPILER_TARGET})
elseif(PONY_RUNTIME_BITCODE AND LLVM_TARGET_TRIPLE)
    set(PONY_RUNTIME_TRIPLE ${LLVM_TARGET_TRIPLE})
elseif(NOT MSVC)
    separate_arguments(_compiler_args NATIVE_COMMAND
        "${CMAKE_C_COMPILER_ARG1}")
    execute_process(
        COMMAND ${CMAKE_C_COMPILER} ${_compiler_args} -dumpmachine
        OUTPUT_VARIABLE PONY_RUNTIME_TRIPLE
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _dumpmachine_rc)
    if(NOT _dumpmachine_rc EQUAL 0)
        set(PONY_RUNTIME_TRIPLE "")
    endif()
endif()

if(NOT CMAKE_C_COMPILER_TARGET AND (PONY_RUNTIME_TRIPLE OR NOT MSVC))
    if(APPLE)
        # The runtime is built for PONY_OSX_PLATFORM, the macOS version ponyc
        # links programs for, not the version of the machine that builds it.
        string(REGEX REPLACE "^([^-]+)-.*$"
            "\\1-apple-macosx${PONY_OSX_PLATFORM}"
            PONY_RUNTIME_TRIPLE "${PONY_RUNTIME_TRIPLE}")
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # check_symbol_exists also fails when features.h doesn't compile, so
        # require that it compiles.
        include(CheckIncludeFile)
        include(CheckSymbolExists)
        include(cmake/RuntimeTriple.cmake)
        check_include_file("features.h" PONY_RUNTIME_HAS_FEATURES_H)
        check_symbol_exists(__GLIBC__ "features.h"
            PONY_RUNTIME_LIBC_IS_GLIBC)
        pony_linux_triple_with_libc(PONY_RUNTIME_TRIPLE
            "${PONY_RUNTIME_TRIPLE}" "${PONY_RUNTIME_HAS_FEATURES_H}"
            "${PONY_RUNTIME_LIBC_IS_GLIBC}")
        pony_triple_may_hide_hard_float(_check_hard_float
            "${PONY_RUNTIME_TRIPLE}")
        if(_check_hard_float)
            include(CheckCSourceCompiles)
            check_c_source_compiles("
#ifndef __ARM_PCS_VFP
#error soft-float
#endif
int main(void) { return 0; }" PONY_RUNTIME_ARM_HARD_FLOAT)
            if(PONY_RUNTIME_ARM_HARD_FLOAT)
                string(APPEND PONY_RUNTIME_TRIPLE "hf")
            endif()
        endif()
    endif()

    if(PONY_RUNTIME_TRIPLE STREQUAL "")
        message(FATAL_ERROR "can't determine the target triple of the Pony "
            "runtime: ${CMAKE_C_COMPILER} ${CMAKE_C_COMPILER_ARG1} "
            "-dumpmachine failed")
    endif()
endif()

if (PONY_CROSS_LIBPONYRT)
    add_subdirectory(src/libponyrt)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_subdirectory(src/crt)
    endif()
    # Cross-built runtime for another arch, installed into the same versioned
    # tree so a host ponyc can link programs for that arch. Must match the arch
    # subdir the main install and package.c use. Not locally verifiable without a
    # cross toolchain -- exercised by the cross-compile CI (see #5588 cross work).
    install(TARGETS libponyrt DESTINATION ${PONY_INSTALL_LIBDIR})
else()
    # The compiler's stack size in bytes. The user's limits can make a stack
    # smaller.
    set(PONY_COMPILER_STACK_SIZE 268435456)
    add_subdirectory(src/libponyc)
    add_subdirectory(src/libponylto)
    add_subdirectory(src/libponyrt)
    add_subdirectory(src/ponyc-compiler)
    add_subdirectory(src/ponylink)

    add_subdirectory(test/libponyc)
    add_subdirectory(test/libponyrt)

    if(CMAKE_INTERPROCEDURAL_OPTIMIZATION
       AND CMAKE_SYSTEM_NAME STREQUAL "OpenBSD")
        # OpenBSD's default thread stack is too small for LLD's ThinLTO
        # threads to generate code for the static initializer that registers
        # a large file's gtest tests, and the link crashes. Compile the test
        # sources to native code instead. Don't turn off IPO for these
        # targets: clang passes its LTO options to the linker only when -flto
        # is on the link line, and without them LLD builds the bitcode in
        # libponyc and the other libraries with its own defaults.
        target_compile_options(libponyc.tests PRIVATE -fno-lto)
        target_compile_options(libponyrt.tests PRIVATE -fno-lto)
    endif()

    add_subdirectory(test/full-program-runner)
    add_subdirectory(test/full-program-tests)

    add_subdirectory(benchmarks/micro/libponyc)
    add_subdirectory(benchmarks/micro/libponyrt)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_subdirectory(src/crt)
    endif()

    add_subdirectory(src/ponyc)
    # ponyc starts ponyc-compiler, and both run ponylink (ponyc only on POSIX),
    # so a rebuilt ponyc needs the compiler and ponylink built from the same
    # source.
    add_dependencies(ponyc ponyc-compiler ponylink)
    # ponyc merges the runtime bitcode into each program it compiles. When the
    # file is missing, it uses the static runtime and reports no error. So a
    # target that runs ponyc needs the bitcode first.
    if(TARGET libponyrt_bc)
        add_dependencies(ponyc libponyrt_bc)
    endif()

    if(NOT WIN32)
        add_subdirectory(test/ponyc-driver)
    endif()

    # The Windows stable-entry-point shim (Unix uses symlinks instead).
    if(WIN32)
        add_subdirectory(src/ponyc-shim)
    endif()

    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PonyGlob.cmake)

    # Without a list of the packages each tool imports, a change to any
    # shared source must invalidate every tool and tool test.
    pony_prereq_glob(TOOL_SHARED_SOURCES "tools/lib/*.pony" "packages/*.pony")

    # Helper for compiling Pony binaries with the just-built ponyc (the tools and
    # the pony-*-tests). See cmake/PonyBinary.cmake.
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PonyBinary.cmake)

    add_subdirectory(tools/pony-lsp)
    add_subdirectory(tools/pony-lint)
    add_subdirectory(tools/pony-doc)
    add_subdirectory(tools/pony-dep)
    add_subdirectory(tools/pony-agent-server)
    add_subdirectory(tools/pony-mutate)

    set(PONY_TOOLS
        tools.pony-lsp tools.pony-lint tools.pony-doc tools.pony-dep
        tools.pony-agent-server tools.pony-mutate)
    add_custom_target(tools)
    add_dependencies(tools ${PONY_TOOLS})
    if(NOT PONY_TOOLS_IN_DEFAULT_BUILD)
        set_target_properties(${PONY_TOOLS} PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()

    # Test binaries compiled with the just-built ponyc. Built on demand, NOT under
    # ALL: each runs ponyc to compile builtin and the stdlib packages, so building
    # them is expensive, and a plain build must not pay for them. Building them
    # under a sanitizer can also run out of memory on a small machine. The tool-tests aggregate target below builds them all. A
    # new tool test goes in PONY_TOOL_TESTS there.
    add_pony_binary(pony-compiler-tests
        NAME pony-compiler-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler/tests
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler
        WATCH ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler/tests)

    add_pony_binary(pony-doc-tests
        NAME pony-doc-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-doc/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-doc)

    add_pony_binary(pony-lint-tests
        NAME pony-lint-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-lint/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-lint)

    add_pony_binary(pony-lsp-tests
        NAME pony-lsp-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-lsp/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-lsp)

    add_pony_binary(pony-dep-tests
        NAME pony-dep-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-dep/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler ${PONY_TOOLS_SSL_LIB_DIR}
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-dep)

    add_pony_binary(pony-agent-server-tests
        NAME pony-agent-server-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-agent-server/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-agent-server)

    add_pony_binary(pony-mutate-tests
        NAME pony-mutate-tests
        SOURCE ${CMAKE_SOURCE_DIR}/tools/pony-mutate/test
        PATHS ${CMAKE_SOURCE_DIR}/tools/pony-mutate
        WATCH ${CMAKE_SOURCE_DIR}/tools/pony-mutate)

    # On-demand aggregate: build every self-hosted tool test in one target. Run
    # `cmake --build <dir> --target tools tool-tests` before `ctest -L tools`.
    set(PONY_TOOL_TESTS
        pony-compiler-tests pony-doc-tests pony-lint-tests pony-lsp-tests
        pony-dep-tests pony-agent-server-tests pony-mutate-tests)
    set(PONY_TOOL_TESTS_TARGET tool-tests)
    add_custom_target(${PONY_TOOL_TESTS_TARGET})
    add_dependencies(${PONY_TOOL_TESTS_TARGET} ${PONY_TOOL_TESTS})

    # ctest registration. The tool test binaries aren't built under ALL (see
    # above); every other test binary is. Labels group the suites: `ci-core` is
    # the core CI suite, `tools` the tool test suites, `frontend` the full
    # programs whose results don't change with the target. Run e.g.
    # `ctest --test-dir <builddir> -L ci-core`.
    enable_testing()

    add_test(NAME check-version COMMAND $<TARGET_FILE:ponyc> --version)
    # The runtime's own tests run without ponyc's ASAN_OPTIONS defaults; see the
    # list of excluded tests where the defaults are set below.
    add_test(NAME libponyrt.tests
        COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:libponyrt.tests>
            -DARGS=--gtest_shuffle -DGTEST=ON
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunTest.cmake)
    set_tests_properties(check-version libponyrt.tests
        PROPERTIES LABELS ci-core)

    # gtest divides libponyc's tests over these entries, which `ctest -j` can run
    # at the same time. Each entry has its own working directory because some
    # tests create files and directories with fixed names there.
    set(_libponyc_shards 8)
    set(_libponyc_tests "")
    foreach(_shard RANGE 1 ${_libponyc_shards})
        set(_name libponyc.tests-${_shard})
        set(_dir ${CMAKE_BINARY_DIR}/libponyc-tests/${_shard})
        file(MAKE_DIRECTORY ${_dir})
        math(EXPR _index "${_shard} - 1")
        add_test(NAME ${_name}
            COMMAND ${CMAKE_COMMAND} -DBIN=$<TARGET_FILE:libponyc.tests>
                -DARGS=--gtest_shuffle -DGTEST=ON
                -DWORKDIR=${_dir}
                -DSTACK_BYTES=${PONY_COMPILER_STACK_SIZE}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunTest.cmake)
        set_tests_properties(${_name} PROPERTIES
            LABELS ci-core
            ENVIRONMENT
                "GTEST_TOTAL_SHARDS=${_libponyc_shards};GTEST_SHARD_INDEX=${_index}")
        list(APPEND _libponyc_tests ${_name})
    endforeach()
    # Some libponyc tests guard against type checks whose cost grows
    # exponentially. With such a bug, their compile runs for hours or never
    # ends, and this timeout turns that into a failure. The tests' input sizes
    # rely on the timeout staying far below that cost. With AddressSanitizer and
    # the debug runtime, the whole suite takes about 4.6 hours on a CI runner, an
    # average of about 2100 s for each of eight entries. gtest prints each test's
    # name before it runs, so the log shows the test that was running.
    set_tests_properties(${_libponyc_tests} PROPERTIES TIMEOUT 7200)

    if(TARGET libponyrt.noscript)
        add_test(NAME libponyrt.noscript
            COMMAND $<TARGET_FILE:libponyrt.noscript>)
        set_tests_properties(libponyrt.noscript PROPERTIES LABELS ci-core)
    endif()

    if(PONY_RUNTIME_BITCODE)
        set(_check_bitcode_args "")
        if(APPLE)
            list(APPEND _check_bitcode_args
                -DPONY_OSX_PLATFORM=${PONY_OSX_PLATFORM})
        endif()
        if(PONY_SANITIZERS_VALUE)
            list(APPEND _check_bitcode_args
                -DSANITIZERS=${PONY_SANITIZERS_VALUE})
        endif()

        add_test(NAME check-runtime-bitcode
            COMMAND ${CMAKE_COMMAND}
                -DDIR=${PONY_OUTPUT_DIR}
                -DLLVM_DIS=${LLVM_TOOLS_BINARY_DIR}/llvm-dis
                ${_check_bitcode_args}
                -P ${CMAKE_SOURCE_DIR}/cmake/CheckRuntimeBitcode.cmake)
        set_tests_properties(check-runtime-bitcode PROPERTIES LABELS ci-core)

        add_test(NAME runtime-bitcode-selection
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -DHOST_TRIPLE=${LLVM_TARGET_TRIPLE}
                -DLLVM_AS=${LLVM_TOOLS_BINARY_DIR}/llvm-as
                -P ${CMAKE_SOURCE_DIR}/cmake/RunRuntimeBitcodeSelection.cmake)
        set_tests_properties(runtime-bitcode-selection PROPERTIES LABELS ci-core)
    endif()

    add_test(NAME pony-doc-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-doc-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    add_test(NAME pony-lsp-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-lsp-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    add_test(NAME pony-lint-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-lint-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    add_test(NAME pony-dep-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-dep-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    add_test(NAME pony-agent-server-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-agent-server-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    set_tests_properties(pony-lint-tests PROPERTIES
        ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-lint-tests")
    set_tests_properties(pony-doc-tests PROPERTIES
        ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-doc-tests")
    set_tests_properties(pony-dep-tests PROPERTIES
        ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-dep-tests")
    set_tests_properties(pony-lsp-tests PROPERTIES
        ENVIRONMENT "PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-lsp-tests")
    set_tests_properties(pony-agent-server-tests PROPERTIES
        ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-agent-server-tests")
    add_test(NAME pony-mutate-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-mutate-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    set_tests_properties(pony-mutate-tests PROPERTIES
        ENVIRONMENT "PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-mutate-tests")
    add_test(NAME pony-compiler-tests
        COMMAND ${PONY_OUTPUT_DIR}/pony-compiler-tests${CMAKE_EXECUTABLE_SUFFIX} --sequential
        WORKING_DIRECTORY ${PONY_OUTPUT_DIR})
    # PONYPATH separates its entries with ':' on Unix but ';' on Windows. The ';'
    # is backslash-escaped so CMake keeps it inside the ENVIRONMENT value instead of
    # splitting it as a list separator. (pony-lint-tests above passes a single path,
    # so it needs no separator and no platform branch.)
    if(WIN32)
        set_tests_properties(pony-compiler-tests PROPERTIES
            ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler\;${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-compiler-tests")
    else()
        set_tests_properties(pony-compiler-tests PROPERTIES
            ENVIRONMENT "PONYPATH=${CMAKE_SOURCE_DIR}/tools/lib/ponylang/pony_compiler:${CMAKE_SOURCE_DIR}/packages;PONYTEST_DB_DIR=${CMAKE_SOURCE_DIR}/.ponytest/pony-compiler-tests")
    endif()
    set_tests_properties(${PONY_TOOL_TESTS} PROPERTIES LABELS tools)

    # A tool test binary can be missing or older than its inputs when ctest
    # runs. ctest adds each tool test's <name>-binary-is-current fixture test to
    # any run that selects the tool test, and doesn't run the tool test when the
    # fixture test fails.
    if(_multi_config)
        set(_build_config_args -DCONFIG=$<CONFIG>)
    else()
        set(_build_config_args "")
    endif()
    function(add_binary_is_current_test _name _target _aggregate _inputs)
        add_test(NAME ${_name}-binary-is-current
            COMMAND ${CMAKE_COMMAND}
                -DINPUTS_FILE=${_inputs}
                -DTARGET=${_target}
                -DAGGREGATE=${_aggregate}
                -DBUILD_DIR=${CMAKE_BINARY_DIR}
                ${_build_config_args}
                -P ${CMAKE_SOURCE_DIR}/cmake/CheckPonyBinaryCurrent.cmake)
        set_tests_properties(${_name}-binary-is-current PROPERTIES
            FIXTURES_SETUP ${_name}-binary LABELS tools)
    endfunction()
    foreach(_tool_test IN LISTS PONY_TOOL_TESTS)
        get_property(_inputs_file GLOBAL PROPERTY
            PONY_BINARY_INPUTS_FILE_${_tool_test})
        if(NOT _inputs_file)
            message(FATAL_ERROR "PONY_TOOL_TESTS lists ${_tool_test}, but no "
                "add_pony_binary call has that NAME. Its add_pony_binary target "
                "and NAME must both be ${_tool_test}.")
        endif()
        add_binary_is_current_test(${_tool_test} ${_tool_test}
            ${PONY_TOOL_TESTS_TARGET} ${_inputs_file})
        set_tests_properties(${_tool_test} PROPERTIES
            FIXTURES_REQUIRED ${_tool_test}-binary)
    endforeach()

    # On a computer with many CPUs, a 32-bit address space has no room for the
    # stacks that these tests need.
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        # pony-mutate doesn't run the compiler in its own process.
        set(_compiling_tools ${PONY_TOOLS})
        list(REMOVE_ITEM _compiling_tools tools.pony-mutate)
        list(TRANSFORM _compiling_tools REPLACE "^tools\\." "")
        foreach(_tool IN LISTS _compiling_tools)
            get_property(_inputs_file GLOBAL PROPERTY
                PONY_BINARY_INPUTS_FILE_${_tool})
            if(NOT _inputs_file)
                message(FATAL_ERROR "PONY_TOOLS lists tools.${_tool}, but no "
                    "add_pony_binary call has the NAME ${_tool}.")
            endif()
            add_binary_is_current_test(${_tool} tools.${_tool} tools
                ${_inputs_file})
            add_test(NAME tool-stack-${_tool}
                COMMAND ${CMAKE_COMMAND}
                    -DTOOL=${_tool}
                    -DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
                    -DBINDIR=${PONY_OUTPUT_DIR}
                    -DPACKAGES=${CMAKE_SOURCE_DIR}/packages
                    -DWORKDIR=${PONY_OUTPUT_DIR}
                    -P ${CMAKE_SOURCE_DIR}/cmake/RunToolStack.cmake)
            set_tests_properties(tool-stack-${_tool} PROPERTIES
                FIXTURES_REQUIRED ${_tool}-binary LABELS tools)
        endforeach()

        # A tool has to start when stacks of the size that it sets don't fit in
        # the user's limit. The stacks of one scheduler thread, the async I/O
        # thread and the tracing thread take more than this limit. A sanitizer's
        # own memory does too.
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT PONY_SANITIZERS_ENABLED)
            add_test(NAME tool-stack-low-memory
                COMMAND sh -c "ulimit -v 700000 && exec \"$0\" --ponymaxthreads 1 --version"
                    ${PONY_OUTPUT_DIR}/pony-lint)
            set_tests_properties(tool-stack-low-memory PROPERTIES
                FIXTURES_REQUIRED pony-lint-binary LABELS tools)
        endif()
    endif()

    get_property(_tool_inputs GLOBAL PROPERTY PONY_BINARY_INPUTS_FILE_pony-lint)
    get_property(_test_inputs GLOBAL PROPERTY PONY_BINARY_INPUTS_FILE_pony-mutate-tests)
    add_test(NAME pony-binary-current-check
        COMMAND ${CMAKE_COMMAND}
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DTOOL_INPUTS=${_tool_inputs}
            -DTEST_INPUTS=${_test_inputs}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunPonyBinaryCurrentCheck.cmake)

    # Compile-then-run ci-core tests. Each compiles Pony sources with the freshly
    # built ponyc and then runs (or diffs) the result, so they depend on ponyc
    # (and, for the full-program tests, the tests.runner target and the test_lib
    # fixtures) already being built under ALL. They go through cmake -P wrappers,
    # which also read the run-time test knobs from the environment -- the debugger
    # to run under (PONY_TEST_DEBUGGER), the full-program timeout
    # (PONY_FULL_PROGRAM_TIMEOUT), the tree checker for full programs
    # (PONY_CHECKTREE), the number of full programs built and run at once
    # (PONY_FULL_PROGRAM_PARALLEL), the part of the programs to run
    # (PONY_FULL_PROGRAM_SHARD), the stdlib excludes
    # (PONY_STDLIB_TEST_EXCLUDES).
    # Those are CI/environment concerns, set at run time with defaults in the
    # wrappers, not baked in at configure.

    set(_full_program_runner
        ${CMAKE_BINARY_DIR}/test/full-program-runner/full-program-runner${CMAKE_EXECUTABLE_SUFFIX})
    # The full-program-tests output dirs can't be created here: PONY_OUTPUT_DIR is
    # a $<CONFIG> genex, so the path isn't known at configure time.
    # RunFullPrograms.cmake creates its --output dir at test time instead.

    add_test(NAME full-programs
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=${_full_program_runner}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/full-program-tests
            -DTEST_LIB=${PONY_OUTPUT_DIR}/test_lib
            -DTESTS=${CMAKE_SOURCE_DIR}/test/full-program-tests
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DDB_NAME=full-programs
            -P ${CMAKE_SOURCE_DIR}/cmake/RunFullPrograms.cmake)

    # Full programs whose results don't change with the target (see
    # test/frontend-programs/README.md).
    add_test(NAME frontend-programs
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=${_full_program_runner}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/frontend-programs
            -DTEST_LIB=${PONY_OUTPUT_DIR}/test_lib
            -DTESTS=${CMAKE_SOURCE_DIR}/test/frontend-programs
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DDB_NAME=frontend-programs
            -DCHECKTREE=ON
            -P ${CMAKE_SOURCE_DIR}/cmake/RunFullPrograms.cmake)

    add_test(NAME midbehavior-gc
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/midbehavior-gc-test
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/midbehavior-gc
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMidbehaviorGC.cmake)

    add_test(NAME output-file-links
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunOutputFileLinks.cmake)
    set_tests_properties(output-file-links PROPERTIES LABELS ci-core)

    add_test(NAME lto-link-options
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DOPTIONS_HEADER=${CMAKE_SOURCE_DIR}/src/common/lto_options.h
            -P ${CMAKE_SOURCE_DIR}/cmake/RunLtoLinkOptions.cmake)
    set_tests_properties(lto-link-options PROPERTIES LABELS ci-core)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND PONY_RUNTIME_TRIPLE)
        add_test(NAME short-triple-links
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -DRUNTIME_TRIPLE=${PONY_RUNTIME_TRIPLE}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunShortTripleLinks.cmake)
        set_tests_properties(short-triple-links PROPERTIES LABELS ci-core)
    endif()

    add_test(NAME runtime-triple-names-libc
        COMMAND ${CMAKE_COMMAND}
            -DMODULE=${CMAKE_SOURCE_DIR}/cmake/RuntimeTriple.cmake
            -P ${CMAKE_SOURCE_DIR}/cmake/RunRuntimeTripleTests.cmake)
    set_tests_properties(runtime-triple-names-libc PROPERTIES LABELS ci-core)

    if(APPLE)
        add_test(NAME macos-link-warnings
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -DPONY_OSX_PLATFORM=${PONY_OSX_PLATFORM}
                -DRUNTIME_BITCODE=${PONY_RUNTIME_BITCODE}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunMacosLinkWarnings.cmake)
        set_tests_properties(macos-link-warnings PROPERTIES LABELS ci-core)

        add_test(NAME macos-ffi-symbols
            COMMAND python3
                ${CMAKE_SOURCE_DIR}/.ci-scripts/check_macos_ffi_symbols.py)
    endif()

    add_test(NAME noalloc-link
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/noalloc-link
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/noalloc-link
            -P ${CMAKE_SOURCE_DIR}/cmake/RunNoAllocLink.cmake)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME sysroot-linker-script
            COMMAND ${CMAKE_COMMAND}
                -DPONYLINK=$<TARGET_FILE:ponylink>
                -DOBJECT=${PONY_OUTPUT_DIR}/crtbeginS.o
                -DOUTPUT=${PONY_OUTPUT_DIR}/sysroot-linker-script
                -P ${CMAKE_SOURCE_DIR}/cmake/RunSysrootLinkerScript.cmake)
        set_tests_properties(sysroot-linker-script PROPERTIES LABELS ci-core)
    endif()

    add_test(NAME full-program-runner-rejects-broken-config
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=${_full_program_runner}
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunBrokenConfig.cmake)

    add_test(NAME asan-options-wrapper
        COMMAND ${CMAKE_COMMAND}
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunAsanOptionsCheck.cmake)

    add_test(NAME test-wrapper-reads-lldb-status
        COMMAND ${CMAKE_COMMAND}
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DPONY_SSL_FLAG=${PONY_SSL_FLAG}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunLldbExitStatus.cmake)

    add_test(NAME compiler-stack
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunCompilerStack.cmake)
    set_tests_properties(compiler-stack PROPERTIES LABELS ci-core)

    # pony-lsp compiles again and again in one process, so a leak adds up there.
    # Keep `--pass final` here and in cmake/RunFrontEndLeaks.cmake the same as
    # `limit` in tools/pony-lsp/compiler_notify.pony. If `limit` is a later pass,
    # these tests miss leaks that make pony-lsp grow.
    #
    # AddressSanitizer uses the last value of an option, so append
    # detect_leaks=1: every test that runs ponyc also gets detect_leaks=0, in
    # front.
    if(PONY_USE_ADDRESS_SANITIZER AND (CMAKE_SYSTEM_NAME STREQUAL "Linux"))
        add_test(NAME front-end-leaks
            COMMAND ponyc --pass final ${CMAKE_SOURCE_DIR}/packages/files)

        function(_add_front_end_leaks_test program)
            add_test(NAME front-end-leaks-${program}
                COMMAND ${CMAKE_COMMAND}
                    -DPONYC=$<TARGET_FILE:ponyc>
                    -DSOURCE=${CMAKE_SOURCE_DIR}/test/front-end-leaks/${program}
                    "-DERRORS=${ARGN}"
                    -P ${CMAKE_SOURCE_DIR}/cmake/RunFrontEndLeaks.cmake)
        endfunction()

        _add_front_end_leaks_test(syntax-error main.pony:3:)
        _add_front_end_leaks_test(undefined-type main.pony:2:)
        _add_front_end_leaks_test(type-errors
            main.pony:13: main.pony:14: main.pony:15: main.pony:16:
            main.pony:17:)
        _add_front_end_leaks_test(tuple-condition-errors
            main.pony:6: main.pony:7: main.pony:10: main.pony:16:
            main.pony:17: main.pony:21: main.pony:22: main.pony:24:)
        _add_front_end_leaks_test(undecided-receiver
            main.pony:39: main.pony:42: main.pony:45: main.pony:48:
            main.pony:53: main.pony:57: main.pony:85:)
        _add_front_end_leaks_test(rejected-member
            main.pony:39: main.pony:43: main.pony:46: main.pony:49:
            main.pony:52: main.pony:55: main.pony:60: main.pony:63:
            main.pony:67: main.pony:72: main.pony:76: main.pony:80:
            main.pony:87: main.pony:95:)
        _add_front_end_leaks_test(impossible-member main.pony:20:)
        set_tests_properties(
            front-end-leaks
            front-end-leaks-syntax-error
            front-end-leaks-undefined-type
            front-end-leaks-type-errors
            front-end-leaks-tuple-condition-errors
            front-end-leaks-undecided-receiver
            front-end-leaks-rejected-member
            front-end-leaks-impossible-member
            PROPERTIES
            LABELS ci-core
            ENVIRONMENT_MODIFICATION
                "ASAN_OPTIONS=string_append::detect_leaks=1")
    endif()

    # _subtype_stack_kb leaves room for other C compilers and CPUs. On a 64-bit
    # CPU, it's too low if the recursive functions of the subtype check hold
    # large local variables and rarely used code. A coverage build isn't
    # optimized in any configuration. A sanitizer makes the frames several times
    # as large.
    if(NOT WIN32 AND NOT PONY_SANITIZERS_VALUE)
        set(_subtype_stack_kb "$<IF:$<CONFIG:Debug>,11264,6144>")

        if(PONY_USE_COVERAGE)
            set(_subtype_stack_kb 11264)
        endif()

        add_test(NAME subtype-stack
            COMMAND ${CMAKE_COMMAND}
                -DPONYC_COMPILER=$<TARGET_FILE:ponyc-compiler>
                -DSTACK_KB=${_subtype_stack_kb}
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunSubtypeStack.cmake)
        set_tests_properties(subtype-stack PROPERTIES LABELS ci-core)

        # Unlike subtype-stack, this has no room added for other C compilers and
        # CPUs: 1 MB is the size that these checks have to fit in.
        foreach(_shape class class-of-tuple class-of-union tuple union
            union-constraint class-constraint isect-constraint)
            add_test(NAME nested-type-stack-${_shape}
                COMMAND ${CMAKE_COMMAND}
                    -DPONYC_COMPILER=$<TARGET_FILE:ponyc-compiler>
                    -DSHAPE=${_shape}
                    -DSTACK_KB=1024
                    -DWORKDIR=${PONY_OUTPUT_DIR}
                    -P ${CMAKE_SOURCE_DIR}/cmake/RunNestedTypeStack.cmake)
            set_tests_properties(nested-type-stack-${_shape}
                PROPERTIES LABELS ci-core)
            list(APPEND _nested_type_tests nested-type-stack-${_shape})
        endforeach()
    endif()

    if(WIN32)
        add_test(NAME ponyc-driver
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DPONYC_COMPILER=$<TARGET_FILE:ponyc-compiler>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunPonycDriverWindows.cmake)
    else()
        add_test(NAME link-handoff
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DPONYC_COMPILER=$<TARGET_FILE:ponyc-compiler>
                -DPONYLINK=$<TARGET_FILE:ponylink>
                -DLAUNCHER=$<TARGET_FILE:ponyc-driver-launcher>
                -DSTUB=$<TARGET_FILE:ponyc-driver-stub>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -DAPPLE=${APPLE}
                -DLINUX=${LINUX}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunLinkHandoff.cmake)
        set_tests_properties(link-handoff PROPERTIES LABELS ci-core)

        add_test(NAME export-header-write-error
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunExportHeaderWriteError.cmake)
        set_tests_properties(export-header-write-error PROPERTIES
            LABELS ci-core)

        add_test(NAME ponyc-driver
            COMMAND ${CMAKE_COMMAND}
                -DPONYC=$<TARGET_FILE:ponyc>
                -DSTUB=$<TARGET_FILE:ponyc-driver-stub>
                -DLAUNCHER=$<TARGET_FILE:ponyc-driver-launcher>
                -DPONYC_COMPILER_NAME=$<TARGET_FILE_NAME:ponyc-compiler>
                -DWORKDIR=${PONY_OUTPUT_DIR}
                -P ${CMAKE_SOURCE_DIR}/cmake/RunPonycDriver.cmake)
    endif()
    set_tests_properties(ponyc-driver PROPERTIES LABELS ci-core)
    # A stand-in compiler that prints a canned error output or crashes, for the
    # runner's expectation checks.
    add_executable(full-program-runner-fake-compiler
        ${CMAKE_SOURCE_DIR}/test/full-program-runner-fixtures/fake-compiler.c)

    add_test(NAME full-program-runner-checks-expectations
        COMMAND ${CMAKE_COMMAND}
            -DRUNNER=${_full_program_runner}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DFAKE_COMPILER=$<TARGET_FILE:full-program-runner-fake-compiler>
            -DTEST_LIB=${PONY_OUTPUT_DIR}/test_lib
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunExpectationChecks.cmake)

    add_test(NAME stdlib
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DSTDLIB_SRC=${CMAKE_SOURCE_DIR}/packages/stdlib
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DBUILD_NAME=stdlib
            -DPONY_SSL_FLAG=${PONY_SSL_FLAG}
            -DPONY_SSL_LIB_DIR=${PONY_SSL_LIB_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunStdlibTest.cmake)

    # The stdlib tests, with each registered package compiled as its own
    # program. Each compile needs about half the peak memory of the combined
    # program.
    add_test(NAME stdlib-per-package
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DSTDLIB_SRC=${CMAKE_SOURCE_DIR}/packages/stdlib
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DBUILD_NAME=stdlib-per-package
            -DPONY_SSL_FLAG=${PONY_SSL_FLAG}
            -DPONY_SSL_LIB_DIR=${PONY_SSL_LIB_DIR}
            -DPER_PACKAGE=ON
            -P ${CMAKE_SOURCE_DIR}/cmake/RunStdlibTest.cmake)

    add_test(NAME stdlib-wrapper-runs-each-package
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunStdlibPerPackageCheck.cmake)

    add_test(NAME examples
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DEXAMPLES=${CMAKE_SOURCE_DIR}/examples
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -DPONY_SSL_FLAG=${PONY_SSL_FLAG}
            -DPONY_SSL_LIB_DIR=${PONY_SSL_LIB_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunExamples.cmake)

    add_test(NAME validate-grammar
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DGRAMMAR=${CMAKE_SOURCE_DIR}/pony.g
            -DWORKDIR=${PONY_OUTPUT_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/CheckGrammar.cmake)

    add_test(NAME tracing-tests
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DTESTS=${CMAKE_SOURCE_DIR}/test/tracing-tests
            -DWORKDIR=${PONY_OUTPUT_DIR}/tracing-tests
            -DSOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DPONY_USE_SYSTEMATIC_TESTING=${PONY_USE_SYSTEMATIC_TESTING}
            -P ${CMAKE_SOURCE_DIR}/cmake/RunTracingTests.cmake)

    add_test(NAME mutation-runtime
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-runtime
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-runtime
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationRuntime.cmake)

    add_test(NAME mutation-monomorphization
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-monomorphization
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-monomorphization
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationMonomorphization.cmake)

    add_test(NAME mutation-inherited-default
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-inherited-default
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-inherited-default
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationInheritedDefault.cmake)

    add_test(NAME mutation-object-literal-providing-its-trait
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-object-literal-providing-its-trait
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-object-literal-providing-its-trait
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationObjectLiteralProvidingItsTrait.cmake)

    add_test(NAME mutation-runner
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DRUNNER=${PONY_OUTPUT_DIR}/pony-mutate${CMAKE_EXECUTABLE_SUFFIX}
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-runner
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-runtime
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationRunner.cmake)

    add_test(NAME mutation-baseline-fail
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DRUNNER=${PONY_OUTPUT_DIR}/pony-mutate${CMAKE_EXECUTABLE_SUFFIX}
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-baseline-fail
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-baseline-fail
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationBaselineFail.cmake)

    add_test(NAME mutation-reports
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DRUNNER=${PONY_OUTPUT_DIR}/pony-mutate${CMAKE_EXECUTABLE_SUFFIX}
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-reports
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-reports
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationReports.cmake)

    add_test(NAME mutation-string
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-string
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-string
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationString.cmake)

    add_test(NAME mutation-scope-check
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-scope-check
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-runtime
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationScopeCheck.cmake)

    add_test(NAME mutation-spawn-error
        COMMAND ${CMAKE_COMMAND}
            -DCOMPILER=$<TARGET_FILE:ponyc>
            -DRUNNER=${PONY_OUTPUT_DIR}/pony-mutate${CMAKE_EXECUTABLE_SUFFIX}
            -DOUTPUT=${PONY_OUTPUT_DIR}/mutation-spawn-error
            -DTEST_SRC=${CMAKE_SOURCE_DIR}/test/mutation-runtime
            -P ${CMAKE_SOURCE_DIR}/cmake/RunMutationSpawnError.cmake)

    set_tests_properties(full-programs midbehavior-gc noalloc-link
        pony-binary-current-check full-program-runner-rejects-broken-config
        full-program-runner-checks-expectations
        test-wrapper-reads-lldb-status asan-options-wrapper
        stdlib stdlib-wrapper-runs-each-package validate-grammar
        PROPERTIES LABELS ci-core)
    set_tests_properties(
        mutation-runtime mutation-monomorphization
        mutation-inherited-default mutation-object-literal-providing-its-trait
        mutation-runner mutation-baseline-fail mutation-reports mutation-string
        mutation-scope-check mutation-spawn-error
        PROPERTIES LABELS ci-weekly)
    set_tests_properties(frontend-programs
        PROPERTIES LABELS "ci-core;frontend")
    set_tests_properties(tracing-tests
        PROPERTIES LABELS "ci-core;tracing")
    set_tests_properties(stdlib
        PROPERTIES TIMEOUT 1800)
    set_tests_properties(stdlib-per-package
        PROPERTIES TIMEOUT 7200)

    # The runtime's C++ tests get none of the defaults: they don't run ponyc and
    # don't link LLVM, so they keep LeakSanitizer and have no container-overflow
    # false positive to suppress. This reaches only the tests registered above
    # it. It prepends the same way as
    # cmake/AsanOptions.cmake does for the build; when ASAN_OPTIONS is unset it
    # leaves a trailing ':', which AddressSanitizer accepts.
    if(PONY_ASAN_DEFAULT_OPTIONS)
        get_property(_pony_tests DIRECTORY PROPERTY TESTS)
        list(REMOVE_ITEM _pony_tests libponyrt.tests libponyrt.noscript)
        set_property(TEST ${_pony_tests} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "ASAN_OPTIONS=string_prepend:${PONY_ASAN_DEFAULT_OPTIONS}:")
    endif()

    # With `ctest -j`, only libponyc's tests and the nested-type-stack tests
    # overlap. Many of the others start several programs at once, measure time,
    # or share files, so they all run alone.
    get_property(_serial_tests DIRECTORY PROPERTY TESTS)
    list(REMOVE_ITEM _serial_tests ${_libponyc_tests} ${_nested_type_tests})
    set_tests_properties(${_serial_tests} PROPERTIES RUN_SERIAL TRUE)

    # Binaries. ponyc, ponyc-compiler and ponylink are executable targets and
    # must be installed together: ponyc starts ponyc-compiler from its own
    # directory, and ponyc-compiler looks for ponylink in its own directory.
    # The tools are custom targets producing a file next to ponyc, so they
    # install by path as PROGRAMS. Test and benchmark binaries are not
    # installed.
    install(TARGETS ponyc ponyc-compiler ponylink
        DESTINATION ${PONY_VERSIONED_DIR}/bin)

    # CMake 4.5 warns when it can't tell which target builds an installed file.
    set(_tool_build_depends "")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
        set(_tool_build_depends BUILD_DEPENDS ${PONY_TOOLS})
    endif()
    install(PROGRAMS
        ${PONY_OUTPUT_DIR}/pony-lsp${CMAKE_EXECUTABLE_SUFFIX}
        ${PONY_OUTPUT_DIR}/pony-lint${CMAKE_EXECUTABLE_SUFFIX}
        ${PONY_OUTPUT_DIR}/pony-doc${CMAKE_EXECUTABLE_SUFFIX}
        ${PONY_OUTPUT_DIR}/pony-dep${CMAKE_EXECUTABLE_SUFFIX}
        ${PONY_OUTPUT_DIR}/pony-agent-server${CMAKE_EXECUTABLE_SUFFIX}
        ${PONY_OUTPUT_DIR}/pony-mutate${CMAKE_EXECUTABLE_SUFFIX}
        DESTINATION ${PONY_VERSIONED_DIR}/bin
        ${_tool_build_depends})

    # Runtime + compiler static libs, into the lib dir ponyc searches at run time
    # (PONY_INSTALL_LIBDIR: ../lib/<arch> on Unix, flat on Windows -- see above).
    # libponyrt and libponyc are real targets. libponyc-standalone.a (an ar-built
    # archive wrapped in a custom target), libponyrt-pic.a (Linux), the crt
    # objects (Linux) are custom-command outputs, installed by path and OPTIONAL
    # so a platform that doesn't produce one doesn't fail the install.
    install(TARGETS libponyrt libponyc DESTINATION ${PONY_INSTALL_LIBDIR})
    install(FILES
        ${PONY_OUTPUT_DIR}/libponyc-standalone.a
        ${PONY_OUTPUT_DIR}/libponyrt-pic.a
        ${PONY_OUTPUT_DIR}/crtbeginS.o
        ${PONY_OUTPUT_DIR}/crtendS.o
        ${PONY_OUTPUT_DIR}/crtbeginT.o
        ${PONY_OUTPUT_DIR}/crtend.o
        ${PONY_OUTPUT_DIR}/libponyrt.bc
        DESTINATION ${PONY_INSTALL_LIBDIR} OPTIONAL)

    install(FILES LICENSE DESTINATION ${PONY_VERSIONED_DIR} COMPONENT licenses)
    install(FILES
        licenses/clang.txt
        licenses/compiler-rt.txt
        licenses/listsort.txt
        licenses/lld.txt
        licenses/llvm.txt
        licenses/msvc-setup.txt
        licenses/regex.txt
        licenses/unicode.txt
        licenses/xxhash.txt
        DESTINATION ${PONY_VERSIONED_DIR}/licenses COMPONENT licenses)
    install(FILES lib/libressl/darwin-arm64/COPYING
        DESTINATION ${PONY_VERSIONED_DIR}/licenses RENAME libressl.txt COMPONENT licenses)

    # The stdlib packages.
    install(DIRECTORY packages/ DESTINATION ${PONY_VERSIONED_DIR}/packages)

    # Clang's resource directory (builtin headers such as stddef.h), built by the
    # libs step alongside LLVM/LLD. ponyc's in-process clang needs it at a known
    # offset from the binary (lib/clang/<ver>/include, like the bundled packages/
    # dir). LLVM installs it under lib/ or lib64/ depending on the distro; install
    # whichever exists. OPTIONAL so an LLD-only libs build (e.g. an older cached
    # build/libs) doesn't fail.
    install(DIRECTORY build/libs/lib/clang
        DESTINATION ${PONY_VERSIONED_DIR}/lib OPTIONAL)
    install(DIRECTORY build/libs/lib64/clang
        DESTINATION ${PONY_VERSIONED_DIR}/lib OPTIONAL)

    # ponyc's own runtime headers, so a C shim can #include <pony.h> and
    # #include <ponyassert.h>. gencshim puts <versioned>/include/pony (plus
    # <versioned>/include for the transitive <pony/detail/atomics.h>) on the shim
    # include path (add_pony_include_args). Layout must match what gencshim
    # expects: the headers a shim names directly at include/pony/, atomics at
    # include/pony/detail/. Kept under pony/ so a shared system include never gets
    # a flat collision-prone name.
    install(FILES src/libponyrt/pony.h
        DESTINATION ${PONY_VERSIONED_DIR}/include/pony)
    install(FILES src/common/pony/detail/atomics.h
        DESTINATION ${PONY_VERSIONED_DIR}/include/pony/detail)
    # pony.h and pony_assert (ponyassert.h) are supported for shims;
    # platform.h/threads.h/paths.h/nixenv.h are its internal include closure,
    # not a committed interface. vcvars.h is omitted on Unix; on Windows
    # platform.h includes it, so it's in the closure there -- gate it on MSVC
    # rather than dropping it outright.
    install(FILES
        src/common/ponyassert.h
        src/common/platform.h
        src/common/nixenv.h
        src/common/threads.h
        src/common/paths.h
        DESTINATION ${PONY_VERSIONED_DIR}/include/pony)
    if(MSVC)
        install(FILES src/common/vcvars.h
            DESTINATION ${PONY_VERSIONED_DIR}/include/pony)
    endif()

    # Stable entry points in <prefix>/bin (and <prefix>/lib) pointing at the
    # active version. On Unix these are symlinks; ponyc resolves its real path
    # (/proc/self/exe, realpath), so running the link lands on the versioned dir.
    # Windows can't (GetModuleFileName returns the link's own path), so each entry
    # point is a copy of the shim (src/ponyc-shim) launched under the tool's name,
    # plus a pony-active-version pointer file the shim reads to find the versioned
    # binary. Skipped when PONY_INSTALL_SYMLINKS is OFF, which is what packaging
    # sets (it stages only the versioned tree). The Unix branch runs last (its
    # EXISTS checks need the versioned files already installed). DESTDIR staging
    # isn't supported, but packaging turns symlinks off, so it never applies.
    if(PONY_INSTALL_SYMLINKS AND NOT WIN32)
        install(CODE "
            set(_prefix \"\${CMAKE_INSTALL_PREFIX}\")
            # Remove stale symlinks an older (pre-versioned) install left under
            # <prefix> pointing into <prefix>/lib/pony/, so an in-place upgrade
            # doesn't leave dangling links behind. The old Makefile install ran
            # this cleanup (#5588).
            foreach(_legacy
                    include/pony.h include/ponyassert.h include/platform.h
                    include/threads.h include/paths.h
                    include/pony/detail/atomics.h lib/libponyrt.a
                    lib/libponyrt-pic.a)
                set(_ll \"\${_prefix}/\${_legacy}\")
                if(IS_SYMLINK \"\${_ll}\")
                    file(READ_SYMLINK \"\${_ll}\" _lt)
                    string(FIND \"\${_lt}\" \"\${_prefix}/lib/pony/\" _pos)
                    if(_pos EQUAL 0)
                        file(REMOVE \"\${_ll}\")
                    endif()
                endif()
            endforeach()
            file(MAKE_DIRECTORY \"\${_prefix}/bin\" \"\${_prefix}/lib\")
            foreach(_tool ponyc pony-lsp pony-lint pony-doc pony-dep pony-agent-server pony-mutate)
                set(_t \"\${_prefix}/${PONY_VERSIONED_DIR}/bin/\${_tool}\")
                if(EXISTS \"\${_t}\")
                    file(CREATE_LINK \"\${_t}\" \"\${_prefix}/bin/\${_tool}\" SYMBOLIC)
                endif()
            endforeach()
            foreach(_lib libponyc.a libponyc-standalone.a)
                set(_l \"\${_prefix}/${PONY_INSTALL_LIBDIR}/\${_lib}\")
                if(EXISTS \"\${_l}\")
                    file(CREATE_LINK \"\${_l}\" \"\${_prefix}/lib/\${_lib}\" SYMBOLIC)
                endif()
            endforeach()
        ")
    elseif(PONY_INSTALL_SYMLINKS AND WIN32)
        foreach(_tool ponyc pony-lsp pony-lint pony-doc pony-dep pony-agent-server pony-mutate)
            install(PROGRAMS $<TARGET_FILE:ponyc-shim>
                DESTINATION bin RENAME ${_tool}.exe)
        endforeach()
        install(CODE
            "file(WRITE \"\${CMAKE_INSTALL_PREFIX}/bin/pony-active-version\" \"${PONYC_VERSION}\")")
    endif()
endif()
