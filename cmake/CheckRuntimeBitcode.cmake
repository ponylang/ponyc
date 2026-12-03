# Assert libponyrt.bc was produced. A clang build with PONY_RUNTIME_BITCODE=ON
# must produce this file; if CMake misconfiguration silently prevents it, the
# graceful fallback in codegen_merge_runtime_bitcode masks the problem.
#
# When PONY_OSX_PLATFORM is given (macOS builds), also assert that the bitcode
# targets that macOS version, the one ponyc links programs for, and not the
# build machine's version.
#
# Args (passed with -D): DIR (where libponyrt.bc is), and for macOS builds
# PONY_OSX_PLATFORM and LLVM_DIS (the llvm-dis binary).
if(NOT EXISTS "${DIR}/libponyrt.bc")
    message(FATAL_ERROR "libponyrt.bc is not in ${DIR}")
endif()

if(PONY_OSX_PLATFORM)
    if(NOT EXISTS "${LLVM_DIS}")
        message(FATAL_ERROR "llvm-dis is not at '${LLVM_DIS}'")
    endif()

    execute_process(
        COMMAND "${LLVM_DIS}" "${DIR}/libponyrt.bc" -o -
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _ir
        ERROR_VARIABLE _err)

    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "llvm-dis failed on libponyrt.bc: ${_err}")
    endif()

    string(REGEX MATCH "target triple = \"[^\"]*\"" _triple "${_ir}")

    if(NOT _triple MATCHES "-apple-macosx${PONY_OSX_PLATFORM}\"$")
        message(FATAL_ERROR "libponyrt.bc has ${_triple}; expected a "
            "macosx${PONY_OSX_PLATFORM} triple")
    endif()
endif()
