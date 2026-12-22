cmake_minimum_required(VERSION 3.25)

# ctest wrapper: link with linker scripts in a --sysroot directory that name a
# file by its absolute path. It checks lib/llvm/patches/lld-sysroot-fallback.diff.
#
# Args (passed with -D): PONYLINK (ponylink), OBJECT (any ELF object file),
# OUTPUT (a scratch directory).

foreach(arg PONYLINK OBJECT OUTPUT)
    if(NOT DEFINED ${arg} OR "${${arg}}" STREQUAL "")
        message(FATAL_ERROR "${arg} must be set")
    endif()
endforeach()

file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}/root/lib" "${OUTPUT}/root-other")
file(COPY_FILE "${OBJECT}" "${OUTPUT}/root/lib/inside.o")
file(COPY_FILE "${OBJECT}" "${OUTPUT}/outside.o")
file(COPY_FILE "${OBJECT}" "${OUTPUT}/root-other/outside.o")
file(CREATE_LINK "${OUTPUT}/root" "${OUTPUT}/link" SYMBOLIC)

# Links a script in the sysroot that names `path`. `expected` is empty if the
# link must work. Otherwise, it's in the linker's error.
function(check name sysroot path expected)
    set(script "${sysroot}/lib/script.so")
    file(WRITE "${root}/lib/script.so" "INPUT(\"${path}\")\n")
    set(result "${OUTPUT}/${name}.so")
    file(WRITE "${OUTPUT}/${name}.args"
        "ld.lld\n-shared\n--sysroot=${sysroot}\n-o\n${result}\n${script}\n")
    execute_process(
        COMMAND "${PONYLINK}" "${OUTPUT}/${name}.args"
        WORKING_DIRECTORY "${OUTPUT}"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output
        RESULT_VARIABLE rc)

    if(expected STREQUAL "")
        if(NOT rc EQUAL 0 OR NOT EXISTS "${result}")
            message(FATAL_ERROR "${name}: the link failed\n${output}")
        endif()
    else()
        if(rc EQUAL 0)
            message(FATAL_ERROR "${name}: linked, but it should fail")
        endif()
        string(FIND "${output}" "${expected}" found)
        if(found EQUAL -1)
            message(FATAL_ERROR
                "${name}: expected '${expected}' in the output:\n${output}")
        endif()
    endif()
endfunction()

set(root "${OUTPUT}/root")

# A path from the root of the sysroot.
check(relative-to-sysroot "${root}" /lib/inside.o "")

# A path that already includes the sysroot, as in Debian's cross toolchains.
check(includes-sysroot "${root}" "${root}/lib/inside.o" "")
check(sysroot-with-slash "${root}/" "${root}/lib/inside.o" "")
check(sysroot-through-link "${OUTPUT}/link" "${root}/lib/inside.o" "")
check(relative-sysroot root "${root}/lib/inside.o" "")

# Files of the build machine. The second directory's name starts with the
# sysroot's name.
check(outside "${root}" "${OUTPUT}/outside.o"
    "cannot find ${OUTPUT}/outside.o inside ${root}")
check(outside-similar-name "${root}" "${OUTPUT}/root-other/outside.o"
    "cannot find ${OUTPUT}/root-other/outside.o inside ${root}")
