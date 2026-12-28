# ctest wrapper: check that ponyc compiles with more than 1 MB of stack, with a
# program that needs more (see DeepTypeChain.cmake). On POSIX, ponyc runs with a
# stack limit of 1 MB, and has to give the compiler more. On Windows, 1 MB is
# the default size of a program's stack.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under).

include("${CMAKE_CURRENT_LIST_DIR}/DeepTypeChain.cmake")

set(_fixture "${WORKDIR}/compiler-stack")
file(REMOVE_RECURSE "${_fixture}")
write_deep_type_chain("${_fixture}" 4000)

set(_command "${PONYC}" --pass=expr .)

if(NOT CMAKE_HOST_WIN32)
    set(_command sh -c "ulimit -S -s 1024 && exec \"$0\" \"$@\"" ${_command})
endif()

execute_process(COMMAND ${_command}
    WORKING_DIRECTORY "${_fixture}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err)

if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "ponyc exited ${_rc}\n${_out}${_err}")
endif()
