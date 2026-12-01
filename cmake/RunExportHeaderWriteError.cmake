# ctest wrapper: check that ponyc reports a failed write of the C header it
# makes for a package with \c_api\ types, and removes the partial header.
#
# ponyc runs with a file size limit of 0 and SIGXFSZ ignored, so the header's
# flush at fclose fails with EFBIG. LLVM installs its own SIGXFSZ handler, which
# prints a "PLEASE submit a bug report" line and lets the write fail, so that
# line in the output is expected. The header is the first file ponyc writes
# with --pass=ir. ponyc's output goes to pipes, which the limit doesn't affect.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under).

set(_fixture "${WORKDIR}/export-header-write-error")
file(REMOVE_RECURSE "${_fixture}")

file(MAKE_DIRECTORY "${_fixture}/capi/lib" "${_fixture}/out")
file(WRITE "${_fixture}/capi/lib/lib.pony"
    "class \\c_api\\ val Foo\n"
    "  let _x: I64\n"
    "  new val create(x: I64) => _x = x\n"
    "  fun val bar(): I64 => _x\n")
file(WRITE "${_fixture}/capi/main.pony"
    "use \"lib\"\n"
    "actor Main\n"
    "  new create(env: Env) => env.out.print(Foo(1).bar().string())\n")

execute_process(
    COMMAND sh -c "trap '' XFSZ; ulimit -f 0; exec \"$0\" \"$@\""
        "${PONYC}" --pass=ir -o "${_fixture}/out" -b prog .
    WORKING_DIRECTORY "${_fixture}/capi"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _stdout
    ERROR_VARIABLE _stderr)
set(_text "${_stdout}${_stderr}")

set(_failures "")

if(_rc EQUAL 0)
    string(APPEND _failures "\n--- ponyc succeeded")
endif()

set(_message "couldn't write export header to [^\n]*lib_export\\.h: ")
if(NOT _text MATCHES "${_message}File too large")
    string(APPEND _failures "\n--- no error for the header write")
endif()

if(EXISTS "${_fixture}/out/lib_export.h")
    string(APPEND _failures "\n--- the partial header was left behind")
endif()

if(_failures)
    message(FATAL_ERROR
        "export-header-write-error failed:${_failures}\n${_text}")
endif()

message(STATUS "export-header-write-error passed")
