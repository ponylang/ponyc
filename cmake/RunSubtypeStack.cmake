# ctest wrapper: check that subtype checks of long chains of types fit in a
# stack of STACK_KB. The ponyc driver and the tools that check types, such as
# pony-lint, set a larger stack size, but the user's limits can make the stack
# smaller. This runs the compiler itself, because the driver would raise the
# limit.
#
# If this fails after a change to the functions that call one another for each
# type of the chain (from is_part_sub_part to the check_fun_* functions in
# type/subtype.c), they take more stack than before. In the chain of
# intersection types, is_isect_sub_interface_members is one of them. In the
# chain of guarded methods, fun_overrides_under_bounds is one.
# PONY_NOINLINE keeps rare code out of them.
#
# Args (passed with -D): PONYC_COMPILER, STACK_KB, WORKDIR (a scratch dir the
# fixture is generated under).

include("${CMAKE_CURRENT_LIST_DIR}/DeepTypeChain.cmake")

set(_fixture "${WORKDIR}/subtype-stack")
file(REMOVE_RECURSE "${_fixture}")
write_deep_type_chain("${_fixture}/nominal" 4000)
write_deep_param_chain("${_fixture}/param" 4000)
write_deep_constraint_chain("${_fixture}/constraint" 4000)
write_deep_guarded_chain("${_fixture}/guarded" 3000)
write_deep_isect_chain("${_fixture}/isect" 3000)

foreach(_chain nominal param constraint guarded isect)
    execute_process(
        COMMAND sh -c "ulimit -S -s ${STACK_KB} || exit 125; exec \"$0\" \"$@\""
            "${PONYC_COMPILER}" --pass=expr ${_chain}
        WORKING_DIRECTORY "${_fixture}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _err)

    if(_rc EQUAL 125)
        message(FATAL_ERROR
            "Can't set a stack limit of ${STACK_KB} KB. The hard limit has to "
            "be at least that.\n${_err}")
    elseif(NOT _rc EQUAL 0)
        message(SEND_ERROR
            "${_chain}: with ${STACK_KB} KB of stack, the compiler ended with "
            "'${_rc}'\n${_out}${_err}")
    endif()
endforeach()
