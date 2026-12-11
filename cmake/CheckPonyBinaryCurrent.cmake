# ctest fixture: fail when a binary that add_pony_binary builds on demand is
# missing, older than one of its inputs, or has an input that doesn't exist, so
# its test doesn't run a stale binary.
#
# Args (passed with -D): INPUTS_FILE (the file add_pony_binary writes: the
# binary's path on the first line, then its inputs, one per line), TARGET (the
# target that builds the binary), AGGREGATE (a target that builds this binary
# and the other binaries of its group), BUILD_DIR (the build directory), CONFIG
# (optional: the configuration, for a multi-config build directory).

file(STRINGS "${INPUTS_FILE}" _lines ENCODING UTF-8)
list(POP_FRONT _lines _exe)
cmake_path(NORMAL_PATH _exe OUTPUT_VARIABLE _exe_shown)

set(_build "cmake --build \"${BUILD_DIR}\"")
if(DEFINED CONFIG)
    string(APPEND _build " --config ${CONFIG}")
endif()
string(CONCAT _fix "Build the binary with:\n  ${_build} --target ${AGGREGATE}\n"
    "or only this binary with:\n  ${_build} --target ${TARGET}")

if(NOT EXISTS "${_exe}")
    message(FATAL_ERROR "${_exe_shown} isn't built. ${_fix}")
endif()

# Microseconds, so an input changed in the same second as the binary still
# counts as newer.
file(TIMESTAMP "${_exe}" _exe_time "%s%f")
foreach(_input IN LISTS _lines)
    if(NOT EXISTS "${_input}")
        message(FATAL_ERROR
            "${_input}, an input of ${_exe_shown}, doesn't exist. The build "
            "updates the input list and rebuilds the binary. ${_fix}")
    endif()
    file(TIMESTAMP "${_input}" _input_time "%s%f")
    if(_input_time GREATER _exe_time)
        message(FATAL_ERROR "${_exe_shown} is older than ${_input}. ${_fix}")
    endif()
endforeach()
