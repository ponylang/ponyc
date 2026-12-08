# Assert libponyrt.bc was produced. A clang build with PONY_RUNTIME_BITCODE=ON
# must produce this file; if CMake misconfiguration silently prevents it, the
# graceful fallback in codegen_merge_runtime_bitcode masks the problem.
#
# When PONY_OSX_PLATFORM is given (macOS builds), also assert that the bitcode
# targets that macOS version, the one ponyc links programs for, and not the
# build machine's version.
#
# When SANITIZERS is given (sanitizer builds), also assert that the bitcode is
# instrumented with each of them: ponyc merges it into every program, and the
# sanitizers don't check an uninstrumented runtime's code in those programs.
#
# Args (passed with -D): DIR (where libponyrt.bc is), LLVM_DIS (the llvm-dis
# binary), PONY_OSX_PLATFORM for macOS builds, and SANITIZERS (comma-separated,
# as in -fsanitize=) for sanitizer builds.
if(NOT EXISTS "${DIR}/libponyrt.bc")
    message(FATAL_ERROR "libponyrt.bc is not in ${DIR}")
endif()

if(NOT PONY_OSX_PLATFORM AND NOT SANITIZERS)
    return()
endif()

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

if(PONY_OSX_PLATFORM)
    string(REGEX MATCH "target triple = \"[^\"]*\"" _triple "${_ir}")

    if(NOT _triple MATCHES "-apple-macosx${PONY_OSX_PLATFORM}\"$")
        message(FATAL_ERROR "libponyrt.bc has ${_triple}; expected a "
            "macosx${PONY_OSX_PLATFORM} triple")
    endif()
endif()

# For each sanitizer, a pattern that only its instrumentation puts in the IR.
# The runtime calls __tsan_* functions itself in ThreadSanitizer builds, so
# those calls don't show that the compiler instrumented it.
set(_mark_address "attributes #[0-9]+ = {[^}]* sanitize_address[ }]")
set(_mark_thread "attributes #[0-9]+ = {[^}]* sanitize_thread[ }]")
set(_mark_undefined "@__ubsan_handle_")

string(REPLACE "," ";" _sanitizers "${SANITIZERS}")
foreach(_sanitizer IN LISTS _sanitizers)
    if(NOT DEFINED _mark_${_sanitizer})
        message(FATAL_ERROR "no check for the ${_sanitizer} sanitizer")
    endif()

    string(REGEX MATCH "${_mark_${_sanitizer}}" _found "${_ir}")

    if(NOT _found)
        message(FATAL_ERROR "libponyrt.bc isn't instrumented with the "
            "${_sanitizer} sanitizer")
    endif()
endforeach()
