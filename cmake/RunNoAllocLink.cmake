cmake_minimum_required(VERSION 3.25)

# ctest wrapper: link programs that use \noalloc\ in each mode that runs the
# link-time check, and link the accepted program in debug mode, which doesn't
# run it.
#
# Args (passed with -D): COMPILER (ponyc), OUTPUT (a scratch directory for the
# builds), TEST_SRC (test/noalloc-link).
#
# The script ignores PONY_DEBUG and PONY_THIN_LTO and uses the same modes on
# every run.

foreach(arg COMPILER OUTPUT TEST_SRC)
    if(NOT DEFINED ${arg} OR "${${arg}}" STREQUAL "")
        message(FATAL_ERROR "${arg} must be set")
    endif()
endforeach()

if(CMAKE_HOST_WIN32)
    set(_exe ".exe")
else()
    set(_exe "")
endif()

set(_marked [=[is marked \\noalloc\\]=])
set(_diagnostic
    [=[function '([^']*)' is marked \\noalloc\\ but performs (.*)$]=])

# Compile program `program` in `mode` (full, thin or debug). Sets `dir` to the
# output directory, `rc` to ponyc's exit code, `output` to ponyc's full output
# and `diagnostics` to the lines of that output that report a \noalloc\
# violation.
function(compile program mode)
    set(flags "")
    if(mode STREQUAL "thin")
        list(APPEND flags --thin-lto)
    elseif(mode STREQUAL "debug")
        list(APPEND flags -d)
    endif()
    set(dir "${OUTPUT}/${program}-${mode}")
    file(REMOVE_RECURSE "${dir}")
    file(MAKE_DIRECTORY "${dir}")
    set(log "${dir}.log")
    execute_process(
        COMMAND "${COMPILER}" ${flags} -o "${dir}" "${TEST_SRC}/${program}"
        OUTPUT_FILE "${log}"
        ERROR_FILE "${log}"
        RESULT_VARIABLE result)
    file(READ "${log}" text)
    if(text MATCHES "too many errors emitted")
        message(FATAL_ERROR
            "${program} (${mode}): the linker stopped reporting errors\n${text}")
    endif()
    file(STRINGS "${log}" lines REGEX "${_marked}")
    set(dir "${dir}" PARENT_SCOPE)
    set(rc "${result}" PARENT_SCOPE)
    set(diagnostics "${lines}" PARENT_SCOPE)
    set(output "${text}" PARENT_SCOPE)
endfunction()

# The \noalloc\ methods in rejected/main.pony that must fail, and the
# description each one's diagnostic must give. The names are matched without the capability and the mangled suffix,
# which differ between reifications.
set(_rejected_methods
    "__make_|a heap allocation"
    "__one_|a heap allocation"
    "__escape_|a heap allocation"
    "__shared_|a heap allocation"
    "Holder_[a-z]+_create_|a heap allocation"
    "__ffi_|an FFI call")

foreach(mode full thin)
    compile(rejected ${mode})
    if(rc EQUAL 0)
        message(FATAL_ERROR "rejected (${mode}): linked, but it should fail")
    endif()
    if(EXISTS "${dir}/rejected${_exe}")
        message(FATAL_ERROR "rejected (${mode}): an executable was written")
    endif()

    set(seen "")
    foreach(line IN LISTS diagnostics)
        string(STRIP "${line}" line)
        if(NOT line MATCHES "${_diagnostic}")
            message(FATAL_ERROR
                "rejected (${mode}): unexpected diagnostic: ${line}")
        endif()
        set(name "${CMAKE_MATCH_1}")
        set(description "${CMAKE_MATCH_2}")
        if(line IN_LIST seen)
            message(FATAL_ERROR "rejected (${mode}): reported twice: ${line}")
        endif()
        list(APPEND seen "${line}")

        set(known FALSE)
        foreach(entry IN LISTS _rejected_methods)
            string(REPLACE "|" ";" entry "${entry}")
            list(GET entry 0 pattern)
            list(GET entry 1 expected)
            if(name MATCHES "${pattern}")
                set(known TRUE)
                if(NOT description STREQUAL expected)
                    message(FATAL_ERROR
                        "rejected (${mode}): ${name} performs '${description}',"
                        " expected '${expected}'")
                endif()
            endif()
        endforeach()
        if(NOT known)
            message(FATAL_ERROR "rejected (${mode}): unexpected function: ${name}")
        endif()
    endforeach()

    foreach(entry IN LISTS _rejected_methods)
        string(REPLACE "|" ";" entry "${entry}")
        list(GET entry 0 pattern)
        set(found FALSE)
        foreach(line IN LISTS seen)
            if(line MATCHES "${_diagnostic}" AND CMAKE_MATCH_1 MATCHES "${pattern}")
                set(found TRUE)
            endif()
        endforeach()
        if(NOT found)
            message(FATAL_ERROR
                "rejected (${mode}): no diagnostic for ${pattern}\n${output}")
        endif()
    endforeach()
endforeach()

foreach(mode full thin debug)
    compile(accepted ${mode})
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "accepted (${mode}): ponyc failed\n${output}")
    endif()
    if(NOT "${diagnostics}" STREQUAL "")
        message(FATAL_ERROR "accepted (${mode}): ${diagnostics}")
    endif()
    execute_process(
        COMMAND "${dir}/accepted${_exe}"
        OUTPUT_VARIABLE stdout
        RESULT_VARIABLE run_rc)
    string(REPLACE "\r\n" "\n" stdout "${stdout}")
    if(NOT run_rc EQUAL 0)
        message(FATAL_ERROR "accepted (${mode}): exited ${run_rc}")
    endif()
    if(NOT stdout STREQUAL "5\n8\nc\n7\ntrue\n")
        message(FATAL_ERROR "accepted (${mode}): unexpected output:\n${stdout}")
    endif()
endforeach()
