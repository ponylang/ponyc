# ctest wrapper: check that ponyc, and a program built with --mutate, don't
# write through a link that someone else put at one of their predictable
# output file names.
#
# For each output name, the test puts a link to a victim file that holds
# ORIGINAL at the name, runs ponyc or the program, and checks that the victim
# still holds ORIGINAL and that the name is no longer a link. It uses hard
# links on every platform, because an unprivileged Windows user can create
# one, and symlinks too except on Windows. One case puts a link to a directory at
# the name of a header directory: a symlink, or a junction on Windows.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under).

set(_fixture "${WORKDIR}/output-file-links")
file(REMOVE_RECURSE "${_fixture}")

file(MAKE_DIRECTORY "${_fixture}/prog")
file(WRITE "${_fixture}/prog/main.pony"
    "actor Main\n  new create(env: Env) => env.out.print(\"prog\")\n")

# The program has a \c_api\ class, so ponyc writes a C header for it, named
# after the program.
file(MAKE_DIRECTORY "${_fixture}/capi")
file(WRITE "${_fixture}/capi/main.pony"
    "class \\c_api\\ val Foo\n"
    "  let _x: I64\n"
    "  new val create(x: I64) => _x = x\n"
    "  fun val bar(): I64 => _x\n"
    "actor Main\n"
    "  new create(env: Env) => env.out.print(Foo(1).bar().string())\n")

# This one also has a C file, so ponyc writes export.h in a directory for the
# headers that the C file can include.
file(MAKE_DIRECTORY "${_fixture}/cshim")
file(READ "${_fixture}/capi/main.pony" _capi)
file(WRITE "${_fixture}/cshim/main.pony" "${_capi}")
file(WRITE "${_fixture}/cshim/shim.c"
    "#include \"export.h\"\n"
    "int64_t shim(void* foo) { return Foo_bar(foo); }\n")

set(_failures "")

function(fail _case _text)
    set(_failures "${_failures}\n--- ${_case}: ${_text}" PARENT_SCOPE)
endfunction()

if(WIN32)
    set(_kinds hard)
else()
    set(_kinds symlink hard)
endif()

# Run ponyc in the fixture directory _dir. Sets _rc and _text in the caller.
macro(run_ponyc _dir)
    execute_process(
        COMMAND "${PONYC}" ${ARGN}
        WORKING_DIRECTORY "${_fixture}/${_dir}"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(_text "${_stdout}${_stderr}")
endmacro()

# Make the output directory _out, and in it a link of kind _kind at each name
# in ARGN, each to its own victim file that holds ORIGINAL.
function(plant _out _kind)
    file(REMOVE_RECURSE "${_out}")
    file(MAKE_DIRECTORY "${_out}" "${_out}.victims")

    foreach(_name IN LISTS ARGN)
        set(_victim "${_out}.victims/${_name}")
        file(WRITE "${_victim}" "ORIGINAL")

        if(_kind STREQUAL "symlink")
            file(CREATE_LINK "${_victim}" "${_out}/${_name}" SYMBOLIC)
        else()
            file(CREATE_LINK "${_victim}" "${_out}/${_name}")
        endif()
    endforeach()
endfunction()

# Check that each name's victim still holds ORIGINAL and that the name is no
# longer a symlink.
function(check_victims _case _out)
    foreach(_name IN LISTS ARGN)
        file(READ "${_out}.victims/${_name}" _contents)

        if(NOT _contents STREQUAL "ORIGINAL")
            fail("${_case}" "the victim of the link at ${_name} changed")
            set(_failures "${_failures}" PARENT_SCOPE)
        endif()

        if(IS_SYMLINK "${_out}/${_name}")
            fail("${_case}" "${_name} is still a symlink")
            set(_failures "${_failures}" PARENT_SCOPE)
        endif()
    endforeach()
endfunction()

# Check that ponyc or the program wrote a new file at each name: not a
# directory, not missing, and not the victim's contents, which a hard link left
# in place would still show.
function(check_files _case _out)
    foreach(_name IN LISTS ARGN)
        set(_path "${_out}/${_name}")

        if(NOT EXISTS "${_path}" OR IS_DIRECTORY "${_path}")
            fail("${_case}" "${_name} wasn't written")
            set(_failures "${_failures}" PARENT_SCOPE)
        else()
            file(READ "${_path}" _contents)

            if(_contents STREQUAL "ORIGINAL")
                fail("${_case}" "${_name} still holds the victim's contents")
                set(_failures "${_failures}" PARENT_SCOPE)
            endif()
        endif()
    endforeach()
endfunction()

foreach(_kind IN LISTS _kinds)
    # Per-package LLVM bitcode.
    set(_case "bitcode-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    set(_names prog.main.bc prog.builtin.bc)
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(prog --pass=bitcode -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    check_files("${_case}" "${_out}" ${_names})

    # LLVM IR.
    set(_case "ir-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    set(_names prog.main.ll)
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(prog --pass=ir -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    check_files("${_case}" "${_out}" ${_names})

    # The C header for a program with \c_api\ types.
    set(_case "export-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    set(_names prog_export.h)
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(capi --pass=ir -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    check_files("${_case}" "${_out}" ${_names})

    # The C header for the program's own C files.
    set(_case "shim-export-${_kind}")
    set(_out "${_fixture}/out-${_case}/prog.main.c_api")
    set(_names export.h)
    file(REMOVE_RECURSE "${_fixture}/out-${_case}")
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(cshim --pass=ir -o "${_fixture}/out-${_case}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    check_files("${_case}" "${_out}" ${_names})

    # The temporary file beside --pass-timings-json. ponyc first checks at
    # startup that it can create it, and later writes the report to it and
    # renames it over the JSON path.
    set(_case "timings-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    set(_names timings.json.tmp)
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(prog --pass=ir "--pass-timings-json=${_out}/timings.json"
        -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    if(EXISTS "${_out}/timings.json.tmp")
        fail("${_case}" "timings.json.tmp was left behind")
    endif()
    check_files("${_case}" "${_out}" timings.json)
    if(EXISTS "${_out}/timings.json")
        file(READ "${_out}/timings.json" _json)
        if(NOT _json MATCHES "^{")
            fail("${_case}" "timings.json isn't the report:\n${_json}")
        endif()
    endif()

    # The linker arguments file, which ponylink removes after the link.
    set(_case "lldargs-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    if(WIN32)
        set(_names prog.exe.lldargs)
    else()
        set(_names prog.lldargs)
    endif()
    plant("${_out}" ${_kind} ${_names})
    run_ponyc(prog -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    if(EXISTS "${_out}/${_names}")
        fail("${_case}" "${_names} was left behind")
    endif()

    # The linker script, which ponyc writes for an ELF link and ponylink
    # removes after the link.
    if(NOT WIN32 AND NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        set(_case "script-${_kind}")
        set(_out "${_fixture}/out-${_case}")
        set(_names prog.ponyc.ld)
        plant("${_out}" ${_kind} ${_names})
        run_ponyc(prog -o "${_out}" -b prog .)
        if(NOT _rc EQUAL 0)
            fail("${_case}" "ponyc exited ${_rc}\n${_text}")
        endif()
        check_victims("${_case}" "${_out}" ${_names})
        if(EXISTS "${_out}/${_names}")
            fail("${_case}" "${_names} was left behind")
        endif()
    endif()

    # The mutation info, and the coverage file that the program writes when
    # it exits. Except on Windows, ponyc writes the mutation info to a
    # temporary file that ponylink renames after the link. The program names
    # the coverage file after argv[0], so the test runs it by its full path.
    set(_case "mutate-${_kind}")
    set(_out "${_fixture}/out-${_case}")
    if(WIN32)
        set(_names prog.mutants.json)
        set(_exe "${_out}/prog.exe")
        set(_coverage prog.exe.coverage)
    else()
        set(_names prog.mutants.json.tmp)
        set(_exe "${_out}/prog")
        set(_coverage prog.coverage)
    endif()
    plant("${_out}" ${_kind} ${_names} ${_coverage})
    run_ponyc(prog --mutate -o "${_out}" -b prog .)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "ponyc exited ${_rc}\n${_text}")
    endif()
    check_victims("${_case}" "${_out}" ${_names})
    check_files("${_case}" "${_out}" prog.mutants.json)
    if(EXISTS "${_out}/prog.mutants.json.tmp")
        fail("${_case}" "prog.mutants.json.tmp was left behind")
    endif()

    execute_process(COMMAND "${_exe}" RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout ERROR_VARIABLE _stderr)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "the program exited ${_rc}\n${_stdout}${_stderr}")
    endif()
    check_victims("${_case}" "${_out}" ${_coverage})
    check_files("${_case}" "${_out}" ${_coverage})
endforeach()

# A link at the directory for the headers that C files can include: a symlink,
# or a junction on Windows, which an unprivileged user can create. ponyc removes
# old headers in that directory, and writes new ones.
set(_case "shim-export-directory")
set(_out "${_fixture}/out-${_case}")
file(REMOVE_RECURSE "${_out}" "${_out}.victim")
file(MAKE_DIRECTORY "${_out}" "${_out}.victim")
foreach(_name export.h p_old_export.h)
    file(WRITE "${_out}.victim/${_name}" "ORIGINAL")
endforeach()
if(WIN32)
    file(TO_NATIVE_PATH "${_out}/prog.main.c_api" _link)
    file(TO_NATIVE_PATH "${_out}.victim" _target)
    execute_process(COMMAND cmd /c mklink /J "${_link}" "${_target}"
        RESULT_VARIABLE _rc OUTPUT_VARIABLE _text ERROR_VARIABLE _text)
    if(NOT _rc EQUAL 0)
        fail("${_case}" "mklink exited ${_rc}\n${_text}")
    endif()
else()
    file(CREATE_LINK "${_out}.victim" "${_out}/prog.main.c_api" SYMBOLIC)
endif()
if(NOT EXISTS "${_out}/prog.main.c_api/p_old_export.h")
    fail("${_case}" "the test's link doesn't work")
endif()
run_ponyc(cshim --pass=ir -o "${_out}" -b prog .)
if(NOT _rc EQUAL 0)
    fail("${_case}" "ponyc exited ${_rc}\n${_text}")
endif()
foreach(_name export.h p_old_export.h)
    set(_contents "")
    if(EXISTS "${_out}.victim/${_name}")
        file(READ "${_out}.victim/${_name}" _contents)
    endif()
    if(NOT _contents STREQUAL "ORIGINAL")
        fail("${_case}" "${_name} changed in the victim of the link")
    endif()
endforeach()
check_files("${_case}" "${_out}/prog.main.c_api" export.h)

if(NOT WIN32)
    # A symlink that ponyc can't remove, because its directory is read-only:
    # the build fails, the error gives the reason, and the victim is
    # untouched. Each case's name is the first file ponyc writes in that
    # directory. Root ignores the directory's permissions, so these cases can't
    # run as root.
    execute_process(COMMAND id -u OUTPUT_VARIABLE _uid
        OUTPUT_STRIP_TRAILING_WHITESPACE)

    # Run ponyc with a symlink at _name in the read-only directory _dir, and
    # check that the error matches _message followed by the reason.
    function(check_unremovable _case _dir _name _message)
        plant("${_dir}" symlink ${_name})
        file(CHMOD "${_dir}" PERMISSIONS OWNER_READ OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        run_ponyc(${ARGN})
        file(CHMOD "${_dir}" PERMISSIONS OWNER_READ OWNER_WRITE
            OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

        if(_rc EQUAL 0)
            fail("${_case}" "ponyc succeeded\n${_text}")
        endif()
        if(NOT _text MATCHES "${_message}[^\n]*: Permission denied")
            fail("${_case}" "no reason in the error\n${_text}")
        endif()

        file(READ "${_dir}.victims/${_name}" _contents)
        if(NOT _contents STREQUAL "ORIGINAL")
            fail("${_case}" "the victim of the link at ${_name} changed")
        endif()

        set(_failures "${_failures}" PARENT_SCOPE)
    endfunction()

    if(NOT _uid STREQUAL "0")
        set(_out "${_fixture}/out-unremovable-ir")
        check_unremovable(unremovable-ir "${_out}" prog.main.ll
            "couldn't write IR to"
            prog --pass=ir -o "${_out}" -b prog .)

        set(_out "${_fixture}/out-unremovable-bitcode")
        check_unremovable(unremovable-bitcode "${_out}" prog.main.bc
            "couldn't write bitcode to"
            prog --pass=bitcode -o "${_out}" -b prog .)

        set(_out "${_fixture}/out-unremovable-export")
        check_unremovable(unremovable-export "${_out}" prog_export.h
            "couldn't write export header to"
            capi --pass=ir -o "${_out}" -b prog .)

        set(_out "${_fixture}/out-unremovable-shim-export")
        check_unremovable(unremovable-shim-export "${_out}" prog.main.c_api
            "couldn't create the directory"
            cshim --pass=ir -o "${_out}" -b prog .)

        set(_out "${_fixture}/out-unremovable-timings")
        check_unremovable(unremovable-timings "${_out}" timings.json.tmp
            "cannot write pass-timings JSON file"
            prog --pass=ir "--pass-timings-json=${_out}/timings.json"
            -o "${_fixture}/out-unremovable-timings-build" -b prog .)

        # The program can't replace the link at its coverage file. It warns
        # with the reason, writes no coverage, and exits as usual.
        set(_case "unremovable-coverage")
        set(_out "${_fixture}/out-${_case}")
        plant("${_out}" symlink prog.coverage)
        run_ponyc(prog --mutate -o "${_out}" -b prog .)
        if(NOT _rc EQUAL 0)
            fail("${_case}" "ponyc exited ${_rc}\n${_text}")
        endif()
        file(CHMOD "${_out}" PERMISSIONS OWNER_READ OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        execute_process(COMMAND "${_out}/prog" RESULT_VARIABLE _rc
            OUTPUT_VARIABLE _stdout ERROR_VARIABLE _stderr)
        file(CHMOD "${_out}" PERMISSIONS OWNER_READ OWNER_WRITE
            OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
        set(_text "${_stdout}${_stderr}")

        if(NOT _rc EQUAL 0)
            fail("${_case}" "the program exited ${_rc}\n${_text}")
        endif()
        set(_warning "cannot write coverage file [^\n]*: Permission denied")
        if(NOT _text MATCHES "${_warning}")
            fail("${_case}" "no reason in the warning\n${_text}")
        endif()
        file(READ "${_out}.victims/prog.coverage" _contents)
        if(NOT _contents STREQUAL "ORIGINAL")
            fail("${_case}" "the victim of the link at prog.coverage changed")
        endif()
    endif()
endif()

if(_failures)
    message(FATAL_ERROR "output-file-links failed:${_failures}")
endif()

message(STATUS "output-file-links passed")
