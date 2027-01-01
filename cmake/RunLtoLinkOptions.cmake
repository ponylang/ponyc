# ctest wrapper: check that ponyc gives lld PONY_LTO_UNSWITCH_OPTION
# (src/common/lto_options.h) in a release build with full LTO, and only there.
# lld rejects an option that it doesn't know, so the full LTO link also checks
# that the option exists in this LLVM.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under), OPTIONS_HEADER (the path of lto_options.h).

file(STRINGS "${OPTIONS_HEADER}" _define
    REGEX "^#define PONY_LTO_UNSWITCH_OPTION ")
if(NOT _define MATCHES "\"(.+)\"")
    message(FATAL_ERROR "no PONY_LTO_UNSWITCH_OPTION in ${OPTIONS_HEADER}")
endif()
set(_option "${CMAKE_MATCH_1}")

set(_fixture "${WORKDIR}/lto-link-options")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}/prog" "${_fixture}/out")
file(WRITE "${_fixture}/prog/main.pony"
    "actor Main\n  new create(env: Env) => env.out.print(\"prog\")\n")

foreach(_mode IN ITEMS --fat-lto --thin-lto --debug)
    execute_process(
        COMMAND "${PONYC}" ${_mode} --verbose 3 -o "${_fixture}/out"
        WORKING_DIRECTORY "${_fixture}/prog"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _out
        ERROR_VARIABLE _out)
    if(NOT _rc EQUAL 0)
        message(FATAL_ERROR "ponyc ${_mode} failed (${_rc}):\n${_out}")
    endif()
    # Without a link command in the output, the check below that the option is
    # absent would pass for the wrong reason.
    if(NOT _out MATCHES "lto-O[0-9]|lldlto=[0-9]")
        message(FATAL_ERROR "ponyc ${_mode} printed no link command:\n${_out}")
    endif()
    string(FIND "${_out}" "${_option}" _at)
    if((_mode STREQUAL "--fat-lto") AND (_at EQUAL -1))
        message(FATAL_ERROR "ponyc ${_mode} didn't pass ${_option}:\n${_out}")
    elseif((NOT _mode STREQUAL "--fat-lto") AND (NOT _at EQUAL -1))
        message(FATAL_ERROR "ponyc ${_mode} passed ${_option}:\n${_out}")
    endif()
endforeach()
