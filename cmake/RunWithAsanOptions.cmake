# cmake -P wrapper: run the command that follows "--" with the build's
# AddressSanitizer defaults in front of ASAN_OPTIONS.
#
# Args (passed with -D): ASAN_DEFAULT_OPTIONS.

include(${CMAKE_CURRENT_LIST_DIR}/AsanOptions.cmake)
pony_prepend_asan_options("${ASAN_DEFAULT_OPTIONS}")

set(_command "")
set(_in_command FALSE)
math(EXPR _last "${CMAKE_ARGC} - 1")

foreach(_i RANGE ${_last})
    if(_in_command)
        list(APPEND _command "${CMAKE_ARGV${_i}}")
    elseif("${CMAKE_ARGV${_i}}" STREQUAL "--")
        set(_in_command TRUE)
    endif()
endforeach()

execute_process(COMMAND ${_command} RESULT_VARIABLE _rc)
if(NOT _rc EQUAL 0)
    list(JOIN _command " " _command_text)
    message(FATAL_ERROR "${_command_text} failed (exit ${_rc})")
endif()
