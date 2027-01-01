# ctest wrapper: check that ponyc loses no memory when it compiles a program
# with errors. The caller turns leak detection on.
#
# Args (passed with -D):
#   PONYC   the ponyc driver
#   SOURCE  the program's directory
#   ERRORS  a list of texts that ponyc must print, such as "main.pony:12:"
execute_process(
    COMMAND ${PONYC} --pass final ${SOURCE}
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _output
    ERROR_VARIABLE _output)

if(_output MATCHES "AddressSanitizer|LeakSanitizer")
    message(FATAL_ERROR
        "AddressSanitizer or LeakSanitizer reported an error:\n${_output}")
endif()

# ponyc exits with 255 for a compile error. Anything else is a crash.
if(NOT _result EQUAL 255)
    message(FATAL_ERROR "ponyc exited with ${_result}:\n${_output}")
endif()

foreach(_error IN LISTS ERRORS)
    string(FIND "${_output}" "${_error}" _found)

    if(_found EQUAL -1)
        message(FATAL_ERROR "ponyc didn't print ${_error}\n${_output}")
    endif()
endforeach()
