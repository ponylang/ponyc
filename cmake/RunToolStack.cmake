# ctest wrapper: check that a tool runs the compiler with more than 1 MB of
# stack. The program that it compiles needs more than that. On POSIX, the tool
# runs with a stack limit of 1 MB. On Windows, 1 MB is the default size of a
# thread's stack.
#
# Args (passed with -D): TOOL (the tool's name), EXE_SUFFIX (the end of the name
# of an executable file, such as .exe), BINDIR (the directory with the tools),
# PACKAGES (the directory with builtin), WORKDIR (a scratch dir the fixtures are
# generated under).

include("${CMAKE_CURRENT_LIST_DIR}/DeepTypeChain.cmake")

set(_fixture "${WORKDIR}/tool-stack/${TOOL}")
file(REMOVE_RECURSE "${_fixture}")
set(ENV{PONYPATH} "${PACKAGES}")

# Write a program whose type check needs a lot of stack. pony-lint runs the type
# checker only if the source has an expression that a rule needs types for, such
# as a match.
function(write_chain)
    write_deep_type_chain("${_fixture}/chain" 2000)
    file(APPEND "${_fixture}/chain/main.pony"
        "    match env.args.size()\n    | 0 => None\n    end\n")
endfunction()

# Write a program that needs a lot of stack to parse. pony-doc and pony-dep stop
# before the types of expressions are checked.
function(write_nested)
    string(REPEAT "(" 4000 _open)
    string(REPEAT ")" 4000 _close)
    file(WRITE "${_fixture}/nested/main.pony"
        "actor Main\n  new create(env: Env) =>\n"
        "    let x: U8 = ${_open}1${_close}\n")
endfunction()

# Each header line of a message to pony-lsp ends with \r\n. On Windows, CMake
# writes \n to a file as \r\n.
if(CMAKE_HOST_WIN32)
    set(_eol "\n")
else()
    set(_eol "\r\n")
endif()

function(write_message _json)
    string(LENGTH "${_json}" _length)
    file(APPEND "${_input}" "Content-Length: ${_length}${_eol}${_eol}${_json}")
endfunction()

set(_input "${_fixture}/input")
file(WRITE "${_input}" "")

# The tool prints the text _expected only after it has compiled the program.
# pony-lint ends with 1, because the program breaks some of its style rules.
set(_expected_rc 0)

if(TOOL STREQUAL "pony-lint")
    write_chain()
    set(_args chain)
    set(_expected "style/")
    set(_expected_rc 1)
elseif(TOOL STREQUAL "pony-agent-server")
    write_chain()
    set(_args chain)
    set(_expected "compilation successful")
elseif(TOOL STREQUAL "pony-lsp")
    write_chain()
    set(_args "")
    set(_expected "Successfully compiled")

    if(CMAKE_HOST_WIN32)
        set(_uri "file:///${_fixture}/chain")
    else()
        set(_uri "file://${_fixture}/chain")
    endif()

    write_message("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"processId\":null,\"rootUri\":\"${_uri}\",\"capabilities\":{}}}")
    write_message("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}")
    write_message("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":\"${_uri}/main.pony\",\"languageId\":\"pony\",\"version\":1,\"text\":\"\"}}}")
elseif(TOOL STREQUAL "pony-doc")
    write_nested()
    set(_args -o docs nested)
    set(_expected "Documentation generated")
elseif(TOOL STREQUAL "pony-dep")
    write_nested()
    file(WRITE "${_fixture}/ext/unused/unused.pony" "primitive Unused\n")
    set(_args clean nested ext)
    set(_expected "removed unused")
else()
    message(FATAL_ERROR "No arguments for the tool '${TOOL}'")
endif()

set(_command "${BINDIR}/${TOOL}${EXE_SUFFIX}" ${_args})

if(NOT CMAKE_HOST_WIN32)
    set(_command sh -c "ulimit -S -s 1024 && exec \"$0\" \"$@\"" ${_command})
endif()

execute_process(COMMAND ${_command}
    WORKING_DIRECTORY "${_fixture}"
    INPUT_FILE "${_input}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err)
string(FIND "${_out}" "${_expected}" _found)

if((_found EQUAL -1) OR (NOT _rc EQUAL _expected_rc))
    string(SUBSTRING "${_err}${_out}" 0 2000 _start)
    message(FATAL_ERROR "${TOOL} ended with '${_rc}', not ${_expected_rc}, or "
        "its output doesn't have '${_expected}'\n${_start}")
endif()
