# ctest wrapper: check which libponyrt.bc ponyc merges into a program.
#
# ponyc merges the first libponyrt.bc on its search path that is built for the
# program's target, and skips any built for another target before it. Each
# case compiles the fixture to IR (--pass=ir, so no cross linker is needed) and
# checks for ponyc's "Skipping" and "Merging runtime" lines:
#   - for the host target, ponyc merges the runtime next to it;
#   - for another architecture or another OS, ponyc skips it and merges
#     nothing;
#   - for another architecture with a libponyrt.bc for that architecture later
#     on the search path (--path), ponyc skips the first and merges that one;
#   - for a runtime ponyc accepts but LLVM's triple comparison doesn't (a gnu
#     runtime for a musl program), the merge gives no triple warning and the
#     program keeps its own triple.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under), HOST_TRIPLE (the target ponyc builds for by
# default), LLVM_AS (the llvm-as binary).

# A PONYPATH from the environment could put another libponyrt.bc on the
# search path.
unset(ENV{PONYPATH})

set(_fixture "${WORKDIR}/runtime-bitcode-selection")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}/prog")
file(WRITE "${_fixture}/prog/main.pony"
    "actor Main\n  new create(env: Env) => None\n")

set(_skipping "Skipping [^\n]*libponyrt.bc: built for")
set(_merging "Merging runtime")
set(_failures "")

function(fail _case _text)
    set(_failures "${_failures}\n--- ${_case}: ${_text}" PARENT_SCOPE)
endfunction()

# Compile the fixture to IR with the extra ponyc arguments in ARGN. Sets _rc
# and _text in the caller.
macro(compile_ir)
    execute_process(
        COMMAND "${PONYC}" -V 2 --pass=ir ${ARGN} -o "${_fixture}/out" .
        WORKING_DIRECTORY "${_fixture}/prog"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(_text "${_stdout}${_stderr}")
endmacro()

# The host triple's architecture and OS, and a triple that differs in each.
string(REGEX MATCH "^[^-]+" _arch "${HOST_TRIPLE}")

if(_arch MATCHES "^(x86_64|amd64)$")
    set(_other_arch aarch64)
else()
    set(_other_arch x86_64)
endif()

if(HOST_TRIPLE MATCHES "-(apple|darwin|macos)")
    set(_other_arch_triple ${_other_arch}-apple-macosx13.0.0)
    set(_other_os_triple ${_arch}-unknown-linux-gnu)
elseif(HOST_TRIPLE MATCHES "-linux")
    string(REGEX REPLACE "^[^-]+-" "${_other_arch}-" _other_arch_triple
        "${HOST_TRIPLE}")
    set(_other_os_triple ${_arch}-unknown-freebsd)
else()
    string(REGEX REPLACE "^[^-]+-" "${_other_arch}-" _other_arch_triple
        "${HOST_TRIPLE}")
    set(_other_os_triple ${_arch}-unknown-linux-gnu)
endif()

compile_ir()

if(NOT _rc EQUAL 0)
    fail(host "ponyc exited with ${_rc}:\n${_text}")
elseif((NOT _text MATCHES "${_merging}") OR (_text MATCHES "${_skipping}"))
    fail(host "expected the runtime to be merged without skipping:\n${_text}")
endif()

foreach(_triple ${_other_arch_triple} ${_other_os_triple})
    compile_ir(--triple ${_triple})

    if(NOT _rc EQUAL 0)
        fail(${_triple} "ponyc exited with ${_rc}:\n${_text}")
    elseif((NOT _text MATCHES "${_skipping}") OR (_text MATCHES "${_merging}"))
        fail(${_triple}
            "expected the host runtime to be skipped and nothing merged:\n${_text}")
    endif()
endforeach()

# A stand-in runtime for the other architecture: an empty module is enough to
# be found and merged.
file(MAKE_DIRECTORY "${_fixture}/other")
file(WRITE "${_fixture}/other/libponyrt.ll"
    "target triple = \"${_other_arch_triple}\"\n")
execute_process(
    COMMAND "${LLVM_AS}" "${_fixture}/other/libponyrt.ll"
        -o "${_fixture}/other/libponyrt.bc"
    RESULT_VARIABLE _as_rc
    ERROR_VARIABLE _as_err)

if(NOT _as_rc EQUAL 0)
    fail(stand-in "llvm-as failed:\n${_as_err}")
else()
    compile_ir(--triple ${_other_arch_triple} --path "${_fixture}/other")

    if(NOT _rc EQUAL 0)
        fail(search "ponyc exited with ${_rc}:\n${_text}")
    elseif((NOT _text MATCHES "${_skipping}") OR (NOT _text MATCHES "${_merging}"))
        fail(search
            "expected the host runtime skipped and the one on --path merged:\n${_text}")
    endif()
endif()

# ponyc accepts a gnu runtime for a musl program, because LLVM labels a musl
# host's runtime gnu. LLVM's linker calls the two triples incompatible.
set(_gnu_triple ${_other_arch}-unknown-linux-gnu)
set(_musl_triple ${_other_arch}-unknown-linux-musl)
file(MAKE_DIRECTORY "${_fixture}/gnu")
file(WRITE "${_fixture}/gnu/libponyrt.ll"
    "target triple = \"${_gnu_triple}\"\n")
execute_process(
    COMMAND "${LLVM_AS}" "${_fixture}/gnu/libponyrt.ll"
        -o "${_fixture}/gnu/libponyrt.bc"
    RESULT_VARIABLE _as_rc
    ERROR_VARIABLE _as_err)

if(NOT _as_rc EQUAL 0)
    fail(gnu-stand-in "llvm-as failed:\n${_as_err}")
else()
    file(REMOVE_RECURSE "${_fixture}/out")
    compile_ir(--triple ${_musl_triple} --path "${_fixture}/gnu")
    file(GLOB _ir_files "${_fixture}/out/*.ll")
    set(_ir "")
    if(_ir_files)
        list(GET _ir_files 0 _ir_file)
        file(READ "${_ir_file}" _ir)
    endif()

    if(NOT _rc EQUAL 0)
        fail(gnu-into-musl "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES "${_merging}")
        fail(gnu-into-musl "expected the gnu runtime to be merged:\n${_text}")
    elseif(_text MATCHES "different target triples")
        fail(gnu-into-musl "triple warning from the runtime merge:\n${_text}")
    elseif(NOT _ir MATCHES "target triple = \"${_musl_triple}\"")
        fail(gnu-into-musl "expected the IR to keep ${_musl_triple}:\n${_ir}")
    endif()
endif()

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "runtime bitcode selection check failed:${_failures}")
endif()
