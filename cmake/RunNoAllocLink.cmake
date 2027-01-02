cmake_minimum_required(VERSION 3.25)

# ctest wrapper: link programs that use \noalloc\ in each mode that runs the
# link-time check. Link the accepted programs in debug mode too, which doesn't
# run it. Run the programs that link.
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

# The \noalloc\ methods in each program that must fail, and the description each
# one's diagnostic must give. The names are matched without the capability and
# the mangled suffix, which differ between reifications. If a virtual call can
# run the function that does it, the description names that one, without the
# suffix. A method can have two descriptions, because only one kind of LTO may
# find out what a virtual call runs.
set(_methods_rejected
    "__make_|a heap allocation"
    "__one_|a heap allocation"
    "__escape_|a heap allocation"
    "__shared_|a heap allocation"
    "Holder[$][a-z]+_create_|a heap allocation"
    "__other_|a heap allocation"
    "__ffi_|an FFI call")
set(_methods_rejected-virtual
    "Allocator[$][a-z]+_made_|a heap allocation"
    "Callers[$][a-z]+_call_notify_|a message send in Sender.notify"
    "Callers[$][a-z]+_call_put_|a message send in Sender.put"
    "Callers[$][a-z]+_call_plain_|a heap allocation in Plain5.plain"
    "Callers[$][a-z]+_call_hidden_|a heap allocation"
    "Callers[$][a-z]+_call_face_|a heap allocation"
    "Callers[$][a-z]+_call_trait_face_|a heap allocation")
set(_methods_rejected-boxed-results
    "Calls[$][a-z]+_kept_|a heap allocation"
    "Calls[$][a-z]+_five_|a heap allocation in Fifth.parse|a heap allocation in Fourth.parse|a heap allocation in Named.parse|a heap allocation in Third.parse|a heap allocation in Unnamed.parse")
set(_methods_rejected-virtual-import
    "Caller[$][a-z]+_call_|a heap allocation in lib$Stores.put"
    "Caller[$][a-z]+_run_twice_|a heap allocation in lib$PutTwice.twice"
    "Caller[$][a-z]+_run_new_|a heap allocation|a heap allocation in lib$New.make"
    "Caller[$][a-z]+_digits_|a heap allocation|a heap allocation in U32.string"
    "Caller[$][a-z]+_nest_|a heap allocation in lib$Nests5.nest"
    "Caller[$][a-z]+_go_|a heap allocation in lib$Allocates5.go"
    "CycleAllocStart[$][a-z]+_apply_|a heap allocation in lib$CycleAlloc5.go")
# Separate from rejected-virtual-import so neither program exceeds ld.lld's
# default --error-limit=20 across $box and $val instantiations.
set(_methods_rejected-cross-thin
    "DetAllocStart[$][a-z]+_apply_|a heap allocation in lib$DetAlloc5.job|a heap allocation in lib$DetNoInlineAlloc.job"
    "Caller[$][a-z]+_held_alloc_|a heap allocation|a heap allocation in lib$DetAlloc5.job"
    "Caller[$][a-z]+_det_noinline_alloc_|a heap allocation|a heap allocation in lib$DetNoInlineAlloc.job"
    "Caller[$][a-z]+_tuple_capture_|a heap allocation"
    "Caller[$][a-z]+_virt_noalloc_capture_|a heap allocation"
    "Caller[$][a-z]+_bare_alloc_|a heap allocation|a heap allocation in lib$BareAlloc5.run"
    "Caller[$][a-z]+_bare_noinline_capture_|a heap allocation"
    "Caller[$][a-z]+_dyn_outer_noinline_|a heap allocation"
    "Caller[$][a-z]+_cap_outer_noinline_|a heap allocation")
set(_methods_rejected-noalloc-import
    "Caller[$][a-z]+_captures_new_|a heap allocation"
    "lib[$]AllocPeek[$][a-z]+_apply_|a heap allocation in lib$BadOp5.run")
set(_methods_rejected-known-receiver
    "Caller[$][a-z]+_tuple_|a heap allocation"
    "Caller[$][a-z]+_tagged_|a heap allocation"
    "Caller[$][a-z]+_two_step_|a heap allocation"
    "Caller[$][a-z]+_noalloc_step_|a heap allocation"
    "Caller[$][a-z]+_match_union_|a heap allocation")
set(_methods_rejected-live-cases
    "Calls[$][a-z]+_live_trait_|a heap allocation"
    "Calls[$][a-z]+_live_number_|a heap allocation"
    "Calls[$][a-z]+_live_field_|a heap allocation"
    "Calls[$][a-z]+_live_store_|a heap allocation"
    "Calls[$][a-z]+_live_next_|a heap allocation")
set(_methods_rejected-virtual-copy
    "Run[$][a-z]+_apply_|a heap allocation")
set(_methods_rejected-recursive
    "Callers[$][a-z]+_call_|a heap allocation")
set(_methods_rejected-runtime
    "_prim_make_|a heap allocation"
    "_prim_create_|an actor creation"
    "_prim_send_|a message send"
    "_prim_realloc_|a heap allocation"
    "_prim_unknown_|an FFI call"
    "_record_make_|a heap allocation"
    "_grow_|a heap allocation")

foreach(program rejected rejected-boxed-results rejected-virtual
    rejected-virtual-import rejected-cross-thin rejected-noalloc-import
    rejected-known-receiver rejected-live-cases rejected-virtual-copy
    rejected-recursive rejected-runtime)
    foreach(mode full thin)
        compile(${program} ${mode})
        if(rc EQUAL 0)
            message(FATAL_ERROR "${program} (${mode}): linked, but it should fail")
        endif()
        if(EXISTS "${dir}/${program}${_exe}")
            message(FATAL_ERROR "${program} (${mode}): an executable was written")
        endif()

        set(seen "")
        foreach(line IN LISTS diagnostics)
            string(STRIP "${line}" line)
            if(NOT line MATCHES "${_diagnostic}")
                message(FATAL_ERROR
                    "${program} (${mode}): unexpected diagnostic: ${line}")
            endif()
            set(name "${CMAKE_MATCH_1}")
            string(REGEX REPLACE
                " in '([^'_]+)[$][a-z]+_([^'_]+)_[^']*', which a virtual call can run$"
                " in \\1.\\2" description "${CMAKE_MATCH_2}")
            if(line IN_LIST seen)
                message(FATAL_ERROR "${program} (${mode}): reported twice: ${line}")
            endif()
            list(APPEND seen "${line}")

            set(known FALSE)
            foreach(entry IN LISTS _methods_${program})
                string(REPLACE "|" ";" entry "${entry}")
                list(GET entry 0 pattern)
                list(SUBLIST entry 1 -1 expected)
                if(name MATCHES "${pattern}")
                    set(known TRUE)
                    if(NOT description IN_LIST expected)
                        message(FATAL_ERROR
                            "${program} (${mode}): ${name} performs '${description}',"
                            " expected '${expected}'")
                    endif()
                endif()
            endforeach()
            if(NOT known)
                message(FATAL_ERROR "${program} (${mode}): unexpected function: ${name}")
            endif()
        endforeach()

        foreach(entry IN LISTS _methods_${program})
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
                    "${program} (${mode}): no diagnostic for ${pattern}\n${output}")
            endif()
        endforeach()
    endforeach()
endforeach()

string(CONCAT _output_accepted
    "5\n8\nc\n7\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\n5\n4\n0\n4\n"
    "area 2, checked 7, chained 7, moved 14, is a square false\n"
    "area 4, checked 7, chained 14, moved 12, is a square true\n"
    "area 6, checked 7, chained 21, moved 12, is a square false\n"
    "area 8, checked 99, chained 28, moved 12, is a square false\n"
    "area 10, checked 7, chained 35, moved 12, is a square false\n"
    "in union 12\n"
    "in intersection 12\nin intersection 13\nin intersection 14\n"
    "in intersection 15\nin intersection 16\n"
    "plot 4\ncheck 8\nbare 24\npair 20\nunused 3\n"
    "first step 13 13\nstep 13\nstep 14\nstep 15\nstep 16\nstep 17\nopaque 4\n"
    "inlined 9\n"
    "converted 11 12 13 14 15\n"
    "defaults 8 3 0 0 5\n"
    "wider 1 2 1 2 1\n"
    "recovered 9 nothing 9 nothing 9\n"
    "folded 6 14\nlent 15 15\nborrow 5 5\nborrow 8 8\nborrow 1 1\n"
    "borrow 4 4\nborrow 0 0\nborrow 15 15\n"
    "job 5\njob 6\njob 7\njob 8\njob 9\n"
    "same 6\nnumber true\n"
    "fold 12\nfold 11\nfold 3\nfold 0\nfold 42\n"
    "nested 5 205\nnested 8 408\nnested 7 102\nnested 16 396\nnested 7 20\n"
    "nested 16 8\nnested 4 204\nnested 5 205\nnested 10 210\nnested 5 205\n"
    "nested 6 206\nnested 8 408\nnested 13 213\nnested 6 206\nnested 5 205\n"
    "nested 23 28\n"
    "nested 5\nnested 8\nnested 7\nnested 16\nnested 20\nnested 6\n"
    "nested 5\nnested 10\nnested 13\n"
    "mid 5\nmid 6\nmid 7\nmid 8\nmid 9\nmid 5\n"
    "cycle 1\ncycle 1\ncycle 3\ncycle 1\ncycle 14\ncycle 1\n"
    "boxed 2\nboxed 2\nboxed 7\nboxed 8\nboxed 9\nboxed 10\nboxed 9 9 2 2\n"
    "cross 5\ncross 6\ncross 7\ncross 8\ncross 1\ncross 5 5 1 5\n"
    "fixed true\nstep 2 6\n"
    "passed 7 7 9 12 12 11 17 18 8 20\n"
    "cross_thin 14 15 15 21 20 14 14 14 71 true 7 8 10 14 36 true\n"
    "cross_thin_tr 15 20 15 17 18 14 15 15 15 12 59 15 25 15 15 6 35 9 12 14\n")
# accepted-known-receiver is a separate program because other code in accepted
# can change how LTO optimizes these calls.
string(CONCAT _output_accepted-known-receiver
    "tuple 11\nnested_tuple 112\nnested_tuple_local 112\ntuple_two_step 13\n"
    "tagged_object 19\ntagged_number 212\ntwo_step 12\nhelper_two_step 13\n"
    "noalloc_two_step 21\nmatch_union 11\nmatch_local 11\n"
    "read 33\nread_some 12\nsum 1794\n")
# accepted-match, accepted-number-match and accepted-two-step are separate
# programs because other calls of \noalloc\ methods in the same program change
# which calls ThinLTO keeps.
string(CONCAT _output_accepted-match
    "global 11\nnew_object 13\nlast_case 23\nembedded 33\n"
    "either 23 23\neither_type 33 33\nsum 20\n")
string(CONCAT _output_accepted-number-match
    "whole 23\nembedded 24\neither 24 23\nselected 7\nin_tuple 10\n"
    "recursive 2127\ncompared 2\nflag 7\nfloat 7\nidentity 2\n"
    "numbers 9 9 10 45 1 1 9 1\n")
string(CONCAT _output_accepted-boxed-results
    "1573257469829227605\n0\n1573257469829227605\n0\n4\n5\n200\n90\n"
    "8\n9\n8 5 10 99 64 6\n9 0 20 99 192 9\n10 0 30 30 320 12\n"
    "11 6 40 40 448 15\n")
string(CONCAT _output_accepted-branch-objects
    "either 23 23\nembedded 24 24\nmixed 23 23\nafter_branch 24 24\n"
    "string 23 23\ntwo_types 22 23\nother_traits 22 21\nvirtual_call 22 21\n"
    "number 2 21\nnumber_or_trait 2 21\nin_loop 18\nkept 101 101 101 101\n")
string(CONCAT _output_accepted-dead-cases
    "new_object 23\ntrait_call 21 22\nother_number 32 51\n"
    "unknown_number 37 51\nfield 21 22\nfield_in_loop 48\n"
    "merged_field 22 21\nmatched_object 2 1\n"
    "shared_helper 23 4\nvirtual_target 23\nvirtual_target 34\n"
    "kept 101 101 101\nlooped 331232131\n")
string(CONCAT _output_accepted-copied-target
    "virtual_target 25\nvirtual_target 1\nvirtual_target 2\n"
    "virtual_target 3\nvirtual_target 4\nvirtual_target 5\n"
    "known_target 25\nkept 101\n")
string(CONCAT _output_accepted-imported-types
    "by_trait 22 21\nby_class 22 21\nprimitive_value 20\n"
    "later_case 22 22\nkept 203\n")
set(_output_accepted-number-or-object
    "inner_match 9 5 5 4\nlater_trait 7 6 7 3 11\nreplaced_number 5 2 9 12\n")
set(_output_accepted-two-step "step 11\nnoalloc_step 12\nsum 1795\n")

# A debug build doesn't put objects on the stack.
foreach(mode full thin)
    compile(unchecked-caller ${mode})
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "unchecked-caller (${mode}): ponyc failed\n${output}")
    endif()
    execute_process(
        COMMAND "${dir}/unchecked-caller${_exe}"
        OUTPUT_VARIABLE stdout
        RESULT_VARIABLE run_rc)
    string(REPLACE "\r\n" "\n" stdout "${stdout}")
    if(NOT run_rc EQUAL 0)
        message(FATAL_ERROR "unchecked-caller (${mode}): exited ${run_rc}")
    endif()
    if(NOT stdout STREQUAL "true\nno heap\nuses the heap\n")
        message(FATAL_ERROR
            "unchecked-caller (${mode}): unexpected output:\n${stdout}")
    endif()
endforeach()

# A debug build keeps a stack frame for every call.
foreach(mode full thin)
    compile(turns ${mode})
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "turns (${mode}): ponyc failed\n${output}")
    endif()
    execute_process(
        COMMAND "${dir}/turns${_exe}"
        OUTPUT_VARIABLE stdout
        RESULT_VARIABLE run_rc)
    string(REPLACE "\r\n" "\n" stdout "${stdout}")
    if(NOT run_rc EQUAL 0)
        message(FATAL_ERROR "turns (${mode}): exited ${run_rc}")
    endif()
    if(NOT stdout STREQUAL "true\n")
        message(FATAL_ERROR
            "turns (${mode}): unexpected output:\n${stdout}")
    endif()
endforeach()

foreach(program accepted accepted-boxed-results accepted-branch-objects
    accepted-copied-target accepted-dead-cases accepted-imported-types
    accepted-known-receiver accepted-match accepted-number-match
    accepted-number-or-object accepted-two-step)
    foreach(mode full thin debug)
        compile(${program} ${mode})
        if(NOT rc EQUAL 0)
            message(FATAL_ERROR "${program} (${mode}): ponyc failed\n${output}")
        endif()
        if(NOT "${diagnostics}" STREQUAL "")
            message(FATAL_ERROR "${program} (${mode}): ${diagnostics}")
        endif()
        execute_process(
            COMMAND "${dir}/${program}${_exe}"
            OUTPUT_VARIABLE stdout
            RESULT_VARIABLE run_rc)
        string(REPLACE "\r\n" "\n" stdout "${stdout}")
        if(NOT run_rc EQUAL 0)
            message(FATAL_ERROR "${program} (${mode}): exited ${run_rc}")
        endif()
        if(NOT stdout STREQUAL "${_output_${program}}")
            message(FATAL_ERROR
                "${program} (${mode}): unexpected output:\n${stdout}")
        endif()
    endforeach()
endforeach()
