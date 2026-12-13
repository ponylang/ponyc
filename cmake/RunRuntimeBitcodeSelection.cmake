# ctest wrapper: check which libponyrt.bc ponyc merges into a program.
#
# ponyc merges the first libponyrt.bc on its search path that is built for the
# program's target, and skips any built for another target before it. Each
# case compiles the fixture to IR (--pass=ir, so no cross linker is needed) and
# checks ponyc's output:
#   - for the host target, ponyc merges the runtime next to it;
#   - for another architecture or another OS, ponyc skips it and merges
#     nothing;
#   - for another architecture with a libponyrt.bc for that architecture later
#     on the search path (--path), ponyc skips the first and merges that one;
#   - for a runtime built for the program's architecture and OS but another C
#     library, ARM float ABI or a newer ARM architecture tier, ponyc reports an
#     error and merges nothing, unless a runtime for the program comes later
#     on the search path, which it merges, or a static runtime may serve the
#     program instead;
#   - for a runtime ponyc accepts but LLVM's triple comparison doesn't (a
#     musl runtime with another vendor), the merge gives no triple warning and
#     the program keeps its own triple.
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

# Write a stand-in runtime for triple into <fixture>/<name>/libponyrt.bc. The
# helpers below are macros, so the fail() calls in them reach _failures here.
macro(stand_in _name _triple)
    file(MAKE_DIRECTORY "${_fixture}/${_name}")
    file(WRITE "${_fixture}/${_name}/libponyrt.ll"
        "target triple = \"${_triple}\"\n")
    execute_process(
        COMMAND "${LLVM_AS}" "${_fixture}/${_name}/libponyrt.ll"
            -o "${_fixture}/${_name}/libponyrt.bc"
        RESULT_VARIABLE _as_rc
        ERROR_VARIABLE _as_err)

    if(NOT _as_rc EQUAL 0)
        fail(${_name}-stand-in "llvm-as failed:\n${_as_err}")
    endif()
endmacro()

# Check that the last compile failed with ponyc's no-runtime error, naming
# each pattern in ARGN.
macro(expect_no_runtime _case)
    if(_rc EQUAL 0)
        fail(${_case} "expected ponyc to fail:\n${_text}")
    elseif(NOT _text MATCHES "no Pony runtime for")
        fail(${_case} "expected the no-runtime error:\n${_text}")
    elseif(_text MATCHES "${_merging}")
        fail(${_case} "expected nothing merged:\n${_text}")
    endif()

    foreach(_pattern ${ARGN})
        if(NOT _text MATCHES "${_pattern}")
            fail(${_case} "expected '${_pattern}' in:\n${_text}")
        endif()
    endforeach()
endmacro()

# Check that the last compile skipped the stand-in in _skipped, merged a
# runtime and kept _triple in the IR.
macro(expect_merged _case _skipped _triple)
    file(GLOB _ir_files "${_fixture}/out/*.ll")
    set(_ir "")
    if(_ir_files)
        list(GET _ir_files 0 _ir_file)
        file(READ "${_ir_file}" _ir)
    endif()

    if(NOT _rc EQUAL 0)
        fail(${_case} "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES "${_merging}")
        fail(${_case} "expected a runtime to be merged:\n${_text}")
    elseif(NOT _text MATCHES "Skipping [^\n]*/${_skipped}/libponyrt.bc")
        fail(${_case}
            "expected ${_skipped}/libponyrt.bc to be skipped:\n${_text}")
    elseif(_text MATCHES "different target triples")
        fail(${_case} "triple warning from the runtime merge:\n${_text}")
    elseif(NOT _ir MATCHES "target triple = \"${_triple}\"")
        fail(${_case} "expected the IR to keep ${_triple}:\n${_ir}")
    endif()
endmacro()

# The C library: ponyc doesn't use a glibc runtime for a musl program. Each
# case targets the other architecture, so ponyc skips the host's own runtime.
set(_gnu_triple ${_other_arch}-unknown-linux-gnu)
set(_musl_triple ${_other_arch}-unknown-linux-musl)
stand_in(gnu ${_gnu_triple})
stand_in(musl ${_other_arch}-pc-linux-musl)

file(REMOVE_RECURSE "${_fixture}/out")
compile_ir(--triple ${_musl_triple} --path "${_fixture}/gnu")
expect_no_runtime(gnu-for-musl "gnu/libponyrt.bc"
    "built for ${_gnu_triple}: another C library")

file(REMOVE_RECURSE "${_fixture}/out")
compile_ir(--triple ${_musl_triple} --path "${_fixture}/gnu"
    --path "${_fixture}/musl")
expect_merged(musl-after-gnu gnu ${_musl_triple})

# ARM: ponyc doesn't use a runtime for a newer architecture tier than the
# program's CPU, or for the other float ABI; it uses one for the same or an
# older tier. Runtime code is the same for v6 and later, so the cases use a v5
# program and a v6 runtime. They use soft-float triples, so a hard-float ARM
# host's own runtime is never a match; a soft-float ARM host's own runtime
# could be, so these cases need another host.
if(NOT HOST_TRIPLE MATCHES "^(arm|thumb)[^-]*-.*-gnueabi$")
    set(_armv5_triple armv5te-unknown-linux-gnueabi)
    stand_in(armv6 armv6-unknown-linux-gnueabi)
    stand_in(armhf armv5te-unknown-linux-gnueabihf)
    stand_in(armv5 armv5te-unknown-linux-gnueabi)

    file(REMOVE_RECURSE "${_fixture}/out")
    compile_ir(--triple ${_armv5_triple} --cpu arm926ej-s
        --path "${_fixture}/armv6" --path "${_fixture}/armhf")
    expect_no_runtime(armv6-for-armv5 "on CPU arm926ej-s"
        "armv6/libponyrt.bc [^\n]*: a newer ARM architecture"
        "armhf/libponyrt.bc [^\n]*: another ARM float ABI")

    file(REMOVE_RECURSE "${_fixture}/out")
    compile_ir(--triple ${_armv5_triple} --cpu arm926ej-s
        --path "${_fixture}/armv6" --path "${_fixture}/armv5")
    expect_merged(armv5-for-armv5 armv6 ${_armv5_triple})
else()
    message(STATUS "Skipping the ARM cases on a soft-float ARM host")
endif()

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "runtime bitcode selection check failed:${_failures}")
endif()
