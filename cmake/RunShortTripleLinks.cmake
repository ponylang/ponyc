# ctest wrapper: check that ponyc links a program when --triple names the
# target without a vendor, such as x86_64-linux-gnu.
#
# The test takes the triple the Pony runtime was built for, removes the
# vendor, and compiles and links a program for that triple. The runtime next
# to ponyc matches the target, so the build needs no other runtime and no
# cross linker.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under), RUNTIME_TRIPLE (the triple the Pony runtime was
# built for, with a vendor: arch-vendor-os-environment).

string(REPLACE "-" ";" _parts "${RUNTIME_TRIPLE}")
list(LENGTH _parts _count)

if(NOT _count EQUAL 4)
    message(FATAL_ERROR
        "expected RUNTIME_TRIPLE as arch-vendor-os-environment, got '${RUNTIME_TRIPLE}'")
endif()

list(GET _parts 0 _arch)
list(GET _parts 2 _os)
list(GET _parts 3 _environment)
set(_short "${_arch}-${_os}-${_environment}")

set(_fixture "${WORKDIR}/short-triple-links")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}/prog" "${_fixture}/out")
file(WRITE "${_fixture}/prog/main.pony"
    "actor Main\n  new create(env: Env) => env.out.print(\"prog\")\n")

execute_process(
    COMMAND "${PONYC}" --triple "${_short}" -o "${_fixture}/out"
    WORKING_DIRECTORY "${_fixture}/prog"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _stdout
    ERROR_VARIABLE _stderr)

if(NOT _rc EQUAL 0)
    message(FATAL_ERROR
        "ponyc --triple ${_short} failed (${_rc}):\n${_stdout}${_stderr}")
endif()

if(NOT EXISTS "${_fixture}/out/prog")
    message(FATAL_ERROR
        "ponyc --triple ${_short} wrote no program:\n${_stdout}${_stderr}")
endif()

message(STATUS "ponyc --triple ${_short} linked a program")
