# ctest wrapper: check that ponyc reports a failed write of the C header it
# makes for a program with \c_api\ types, and removes the partial header. The
# program has one for C outside it, or one for its own C files.
#
# ponyc runs with a file size limit of 0 and SIGXFSZ ignored, so the header's
# flush at fclose fails with EFBIG. LLVM installs its own SIGXFSZ handler, which
# prints a "PLEASE submit a bug report" line and lets the write fail, so that
# line in the output is expected. A header is the first file ponyc writes with
# --pass=ir. ponyc's output goes to pipes, which the limit doesn't affect.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under).

set(_fixture "${WORKDIR}/export-header-write-error")
file(REMOVE_RECURSE "${_fixture}")

set(_failures "")

# name is the fixture, and header is the file whose write has to fail.
function(check_write_error name header)
    set(_out "${_fixture}/${name}-out")
    file(MAKE_DIRECTORY "${_out}")

    execute_process(
        COMMAND sh -c "trap '' XFSZ; ulimit -f 0; exec \"$0\" \"$@\""
            "${PONYC}" --pass=ir -o "${_out}" -b prog .
        WORKING_DIRECTORY "${_fixture}/${name}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(_text "${_stdout}${_stderr}")
    set(_found "")

    if(_rc EQUAL 0)
        string(APPEND _found "\n--- ${name}: ponyc succeeded")
    endif()

    string(REPLACE "." "\\." _pattern "${header}")
    set(_message "couldn't write export header to [^\n]*${_pattern}: ")
    if(NOT _text MATCHES "${_message}File too large")
        string(APPEND _found "\n--- ${name}: no error for the header write")
    endif()

    if(EXISTS "${_out}/${header}")
        string(APPEND _found "\n--- ${name}: the partial header was left behind")
    endif()

    if(_found)
        set(_failures "${_failures}${_found}\n${_text}" PARENT_SCOPE)
    endif()
endfunction()

set(_program
    "class \\c_api\\ val Foo\n"
    "  let _x: I64\n"
    "  new val create(x: I64) => _x = x\n"
    "  fun val bar(): I64 => _x\n"
    "actor Main\n"
    "  new create(env: Env) => env.out.print(Foo(1).bar().string())\n")

file(MAKE_DIRECTORY "${_fixture}/capi")
file(WRITE "${_fixture}/capi/main.pony" ${_program})
check_write_error(capi "prog_export.h")

# Nothing includes the header, so only the error for the write can fail this.
file(MAKE_DIRECTORY "${_fixture}/shim")
file(WRITE "${_fixture}/shim/main.pony" ${_program})
file(WRITE "${_fixture}/shim/shim.c" "int x;\n")
check_write_error(shim "prog.main.c_api/export.h")

if(_failures)
    message(FATAL_ERROR "export-header-write-error failed:${_failures}")
endif()

message(STATUS "export-header-write-error passed")
