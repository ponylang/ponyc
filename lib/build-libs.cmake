# Build and install the vendored LLVM and support libraries.
#
# Run from the repo root:
#   cmake -P lib/build-libs.cmake
#
# Options (pass with -D before -P):
#   -DPRESET=<name>  configure preset (default: libs; on Windows use
#                    libs-windows-x86-64 or libs-windows-arm64).
#   -DJOBS=<n>       parallel build jobs (default: 4; keep it low -- LLVM is
#                    memory-hungry).
#   -DCMAKE_C_COMPILER=<path> -DCMAKE_CXX_COMPILER=<path>  override the compiler
#                    (DragonFly builds LLVM with gcc, not the preset's clang).
#   -DPONYC_LLVM_SOURCE_DIR=<path>  use a prepared llvm-project checkout as-is.
#   -DPONYC_LLVM_ARCHIVE=<path>     use a local copy of the pinned archive.
#   -DPONYC_GBENCHMARK_URL=<url> -DPONYC_GOOGLETEST_URL=<url>  override the
#                    dependency archive locations.
#   -DCMAKE_INSTALL_PREFIX=<path>  installation path (default: build/libs).
#   -DPONY_PIC_FLAG=<flag>  position-independent-code flag (default -fpic; some
#                    64-bit ARM targets need -fPIC).

if(NOT DEFINED PRESET)
    set(PRESET "libs")
endif()
if(NOT DEFINED JOBS)
    set(JOBS "4")
endif()

set(_src "${CMAKE_CURRENT_LIST_DIR}")
set(_build_root "${CMAKE_CURRENT_LIST_DIR}/../build/build_libs")
set(_build "${_build_root}/pinned")
if(PONYC_LLVM_SOURCE_DIR)
    file(REAL_PATH "${PONYC_LLVM_SOURCE_DIR}" PONYC_LLVM_SOURCE_DIR)
    string(SHA256 _source_id "${PONYC_LLVM_SOURCE_DIR}")
    string(SUBSTRING "${_source_id}" 0 12 _source_id)
    set(_build "${_build_root}/local-${_source_id}")
endif()

if(PONYC_LLVM_ARCHIVE)
    file(REAL_PATH "${PONYC_LLVM_ARCHIVE}" PONYC_LLVM_ARCHIVE)
endif()

set(_configure cmake --preset "${PRESET}" -S "${_src}" -B "${_build}"
    "-DPONYC_LLVM_SOURCE_DIR:PATH=${PONYC_LLVM_SOURCE_DIR}"
    "-DPONYC_LLVM_ARCHIVE:FILEPATH=${PONYC_LLVM_ARCHIVE}")
if(DEFINED CMAKE_C_COMPILER)
    list(APPEND _configure "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}")
endif()
if(DEFINED PONY_PIC_FLAG)
    list(APPEND _configure "-DPONY_PIC_FLAG=${PONY_PIC_FLAG}")
endif()
foreach(_option PONYC_GBENCHMARK_URL PONYC_GOOGLETEST_URL CMAKE_INSTALL_PREFIX)
    if(DEFINED ${_option})
        list(APPEND _configure "-D${_option}=${${_option}}")
    endif()
endforeach()

execute_process(COMMAND ${_configure} RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "libs configure failed (exit ${_rc})")
endif()

# CMake compares install timestamps at one-second resolution. When switching
# sources, even a correctly rebuilt library can match the old installed copy.
load_cache("${_build}" READ_WITH_PREFIX _configured_ CMAKE_INSTALL_PREFIX)
file(REAL_PATH "$ENV{DESTDIR}${_configured_CMAKE_INSTALL_PREFIX}" _prefix)
string(SHA256 _prefix_id "${_prefix}")
set(_record "${_build_root}/install-${_prefix_id}")
set(_install_id "${_build}")
if(NOT PONYC_LLVM_SOURCE_DIR)
    file(READ "${_build}/llvm-source/prepared" _prepared)
    string(APPEND _install_id "|${_prepared}")
endif()
if(EXISTS "${_record}.id")
    file(READ "${_record}.id" _last_install)
endif()
if(PONYC_LLVM_SOURCE_DIR OR NOT _install_id STREQUAL _last_install)
    set(ENV{CMAKE_INSTALL_ALWAYS} ON)
    file(REMOVE "${_record}.id")
endif()

execute_process(
    COMMAND cmake --build "${_build}" --config Release --target install --parallel "${JOBS}"
    RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "libs build failed (exit ${_rc})")
endif()
# LLVM versions can remove installed headers and libraries. In particular,
# ponyc-standalone takes every libLLVM archive in the prefix.
set(_manifest "${_build}/install_manifest.txt")
if(EXISTS "${_record}.files")
    file(STRINGS "${_record}.files" _obsolete)
    file(STRINGS "${_manifest}" _installed)
    list(REMOVE_ITEM _obsolete ${_installed})
    foreach(_entry IN LISTS _obsolete)
        set(_file "$ENV{DESTDIR}${_entry}")
        get_filename_component(_parent "${_file}" DIRECTORY)
        file(REAL_PATH "${_parent}" _parent)
        cmake_path(IS_PREFIX _prefix "${_parent}" NORMALIZE _owned)
        if(_owned AND NOT IS_DIRECTORY "${_file}")
            file(REMOVE "${_file}")
        endif()
    endforeach()
endif()
configure_file("${_manifest}" "${_record}.files" COPYONLY)
file(WRITE "${_record}.id" "${_install_id}")
