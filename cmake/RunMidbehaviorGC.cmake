cmake_minimum_required(VERSION 3.25)

# Checks the runs of the behaviors in the list behaviors, which must be in the
# order in which they run. The other arguments say for each run of a behavior
# if the heap is swept during it.
function(check_behavior_sweeps trace actor behaviors)
    file(STRINGS "${trace}" events REGEX
        "\"name\":\"(actor_gc_heap_sweep|actor_behavior_run)\".*\"cat\":\"ACTOR: ${actor}\"")
    set(active_actor "")
    set(expected "")
    foreach(behavior IN LISTS behaviors)
        foreach(want_sweep IN ITEMS ${ARGN})
            list(APPEND expected "${behavior}: heap sweep=${want_sweep}")
        endforeach()
    endforeach()
    list(JOIN behaviors "|" names)
    foreach(event IN LISTS events)
        if(event MATCHES "\"ph\":\"([be])\".*\"id\":\"([^\"]+)\".*\"behavior_name\":\"${actor}[.](${names})\"")
            if(CMAKE_MATCH_1 STREQUAL "b")
                if(active_actor OR "${expected}" STREQUAL "")
                    message(FATAL_ERROR "Unexpected start of ${actor}.${CMAKE_MATCH_3}")
                endif()
                set(active_actor "${CMAKE_MATCH_2}")
                set(swept FALSE)
            else()
                if(NOT active_actor STREQUAL CMAKE_MATCH_2)
                    message(FATAL_ERROR "Unmatched end of ${actor}.${CMAKE_MATCH_3}")
                endif()
                set(observed "${CMAKE_MATCH_3}: heap sweep=${swept}")
                list(POP_FRONT expected want)
                if(NOT observed STREQUAL want)
                    message(FATAL_ERROR "${actor}: expected ${want}, observed ${observed}")
                endif()
                set(active_actor "")
            endif()
        elseif(active_actor AND NOT swept AND event MATCHES
            "\"name\":\"actor_gc_heap_sweep\".*\"ph\":\"e\".*\"id\":\"${active_actor}\"")
            set(swept TRUE)
        endif()
    endforeach()
    if(active_actor OR NOT "${expected}" STREQUAL "")
        message(FATAL_ERROR "${actor}: missing a complete run for ${expected}")
    endif()
endfunction()

# Checks that the actor swept its heap `min` to `max` times during the first run
# of each behavior.
function(check_sweep_count trace actor behaviors min max)
    file(STRINGS "${trace}" events REGEX
        "\"name\":\"(actor_gc_heap_sweep|actor_behavior_run)\".*\"cat\":\"ACTOR: ${actor}\"")
    set(active "")
    foreach(event IN LISTS events)
        if(event MATCHES "\"ph\":\"([be])\".*\"behavior_name\":\"${actor}[.]([^\"]+)\"")
            if(CMAKE_MATCH_1 STREQUAL "e")
                set(active "")
            elseif(NOT DEFINED sweeps_${CMAKE_MATCH_2})
                set(active "${CMAKE_MATCH_2}")
                set(sweeps_${active} 0)
            endif()
        elseif(active AND event MATCHES
            "\"name\":\"actor_gc_heap_sweep\".*\"ph\":\"e\"")
            math(EXPR sweeps_${active} "${sweeps_${active}} + 1")
        endif()
    endforeach()
    foreach(behavior IN LISTS behaviors)
        set(sweeps "${sweeps_${behavior}}")
        if(sweeps STREQUAL "" OR sweeps LESS min OR sweeps GREATER max)
            message(FATAL_ERROR
                "Expected ${min} to ${max} sweeps in ${actor}.${behavior}, found ${sweeps}")
        endif()
    endforeach()
endfunction()

# An optional fifth argument names a variable that receives the matched
# behavior-end events.
function(check_behavior_ends trace actor behavior count)
    file(STRINGS "${trace}" ends REGEX
        "\"name\":\"actor_behavior_run\".*\"ph\":\"e\".*\"behavior_name\":\"${actor}[.]${behavior}\"")
    list(LENGTH ends end_count)
    if(NOT end_count EQUAL count)
        message(FATAL_ERROR
            "Expected ${count} ${actor}.${behavior} behavior ends, found ${end_count}")
    endif()
    if(ARGC GREATER 4)
        set(${ARGV4} "${ends}" PARENT_SCOPE)
    endif()
endfunction()

foreach(mode debug release)
    set(flags "")
    if(mode STREQUAL "debug")
        list(APPEND flags -d)
    endif()
    if(DEFINED ENV{PONY_THIN_LTO} AND "$ENV{PONY_THIN_LTO}" STREQUAL "1")
        list(APPEND flags --thin-lto)
    endif()
    set(dir "${OUTPUT}/${mode}")
    file(MAKE_DIRECTORY "${dir}")
    execute_process(
        COMMAND "${COMPILER}" ${flags} -o "${dir}" "${TEST_SRC}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(trace "${dir}/ponytrace.json")
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" Main _churn TRUE FALSE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            check-finalizers --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_ends("${trace}" Main _churn 2 churn_ends)
    foreach(event IN LISTS churn_ends)
        if(NOT event MATCHES [=["unscheduled":false[,}]]=])
            message(FATAL_ERROR "Incorrect unscheduled state in ${event}")
        endif()
    endforeach()
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            transfer --ponymaxthreads=2 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _Owner _self_send TRUE)
    check_behavior_sweeps("${trace}" _Owner _while_sent TRUE)
    check_behavior_sweeps("${trace}" _Writer _start TRUE)
    check_behavior_sweeps("${trace}" _Reader read TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            alias-order --ponymaxthreads=2 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _AliasSender _churn TRUE)
    check_behavior_sweeps("${trace}" _AliasReceiver tag_first TRUE)
    check_behavior_sweeps("${trace}" _AliasReceiver val_first TRUE)
    check_behavior_sweeps("${trace}" _AliasReceiver check TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            dropped-finalizer --ponymaxthreads=2 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _SendsParent _run TRUE)
    check_behavior_sweeps("${trace}" _SendsChild _run TRUE)
    check_behavior_sweeps("${trace}" _DropsReceived receive TRUE)
    check_behavior_sweeps("${trace}" _DropsOuter _run TRUE)
    check_behavior_sweeps("${trace}" _DropsPointerHolder _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            recursion --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _Recurser _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            wide-recursion --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _WideRecurser _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            unwind --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _Unwinder _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            result --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _Returner _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            union-result --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    # Fail the run if either _UnionResult behavior didn't finish.
    check_behavior_ends("${trace}" _UnionResult _recursive 1)
    check_behavior_ends("${trace}" _UnionResult _never_polls 1)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            loop-entry --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _LoopEntry _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            nested-loop-entry --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _NestedLoopEntry _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            allocating-outer-loop --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _AllocatingOuterLoop _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            rootless-loop-entry --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _RootlessLoopEntry _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            allocating-loop-entry --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _AllocatingLoopEntry _run TRUE TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            stack-iterator --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _StackIterator _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            reassigned-field --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _ReassignedField _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            nested-stack-objects --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _NestedStackObjects _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            allocating-loop --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _AllocatingLoop _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            omitted-argument --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(behaviors _run _keep_defaults)
    check_behavior_sweeps("${trace}" _OmittedArgument "${behaviors}" TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-own-heap --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _OwnHeapStruct _run TRUE)
    file(REMOVE "${trace}")
    # A struct that is an embed field of an actor, or is inside an embed class
    # or an embed struct of the actor, is in the actor's own memory. A store
    # into it doesn't stop collection during behaviors.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-actor-embed --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _ActorEmbedStruct _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-actor-embed-class --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _ActorEmbedClassStruct _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-actor-embed-struct --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _ActorEmbedStructStruct _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-class-embed --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _ClassEmbedStruct _run TRUE)
    file(REMOVE "${trace}")
    # A store into a struct in a foreign function's memory stops collection
    # during behaviors. The control mode leaves the store out and collects.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-native --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _NativeStruct _run FALSE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-native-control --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _NativeStruct _run TRUE)
    file(REMOVE "${trace}")
    # A store into a struct in the actor's heap comes first. The store into the
    # foreign function's memory must still stop collection during behaviors.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-heap-then-native --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _HeapThenNativeStruct _run FALSE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-other-heap --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _OtherHeapStruct _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-other-heap-val --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _OtherHeapValStruct _check TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-local --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _LocalStruct _run TRUE)
    file(REMOVE "${trace}")
    # In struct-local-choice, struct-local-loop and struct-local-callee, a
    # store into a struct that doesn't outlive a method keeps its check. If an
    # optimized build put that struct on the stack, the store would stop
    # collection during behaviors.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-local-choice --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _LocalStructChoice _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-local-loop --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _LocalStructLoop _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-local-callee --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _LocalStructCallee _run TRUE)
    file(REMOVE "${trace}")
    # Like struct-native, struct-native-control and struct-local, but the store
    # is in a method of another package.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-package-native --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _PackageNativeStruct _run FALSE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-package-native-control --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _PackageNativeStruct _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            struct-package-local --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _PackageLocalStruct _run TRUE)
    file(REMOVE "${trace}")
    # A debug build keeps a stack frame for every call.
    if(mode STREQUAL "release")
        execute_process(
            COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
                deep-recursion --ponymaxthreads=1 --ponynoscale
                --ponytracingcategories=actor_behavior,actor_gc
            WORKING_DIRECTORY "${dir}"
            COMMAND_ERROR_IS_FATAL ANY)
        set(behaviors count return_nothing build after_another_call dispatch
            dispatch_with_default dispatch_with_more_defaults
            inherited_with_default apply_with_default
            return_call return_call_then_read return_loop_then_read
            return_this return_parameter keep_an_object return_none_in_turns
            maybe_return_none maybe_return_none_deep call_in_loop_else
            more_arguments return_a_local pass_on_counted pass_on_matched
            pass_on_chosen pass_on_converted pass_on_matched_bool
            pass_on_guarded pass_on_counted_in_turns pass_on_matched_in_turns
            return_this_in_turns return_this_often return_this_or_another
            return_pointer fewer_parameters collecting_default)
        check_behavior_sweeps("${trace}" _DeepRecursion "${behaviors}" TRUE)
        # Each collection walks all frames of the recursion. If the next one
        # didn't wait longer because of that, there would be hundreds.
        check_sweep_count("${trace}" _DeepRecursion return_this_in_turns 1 100)
        file(REMOVE "${trace}")
    endif()
    # Cloning an empty array copies zero elements to a null pointer.
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            array-empty-clone --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    check_behavior_sweeps("${trace}" _EmptyArrayClone _run TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            fun-tag --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(fun_tag_behaviors _ref _val _box _self_ref _primitive_val
        _interface_ref _rec_ref)
    check_behavior_sweeps("${trace}" _FunTag "${fun_tag_behaviors}" TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            call-positions --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(call_positions _elseif _elseif_else _elseif_loop _elseif_condition
        _iftype _with _with_loop _return _break _tuple _tuple_second _receiver
        _receiver_object _left _right _second_argument _object_arguments _not
        _if_condition _while_condition _while_condition_again
        _repeat_condition _guard _guard_small_number _match_operand
        _after_consume _loop_after_consume _unassigned _after_for _in_for
        _after_with _after_destructure _after_array_literal
        _after_destructuring_for _array_argument _chain _chain_value _try_body
        _then_clause _identity _consumed_isos
        _chain_of_an_iso _recursion_with_a_struct)
    check_behavior_sweeps("${trace}" _CallPositions "${call_positions}" TRUE)
    check_behavior_sweeps("${trace}" _CallPositions _untraceable_argument FALSE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            called-by-codegen --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    # The loop in _Filled.sum can also collect, but only a few times. The
    # minimum is higher, so that the code under test has to collect. In
    # recursive_default_and_method, the recursive method alone reaches the
    # minimum, so the count doesn't show that the default argument collects.
    set(behaviors default_argument later_default parameter_types
        fewer_parameters many_classes_default many_classes_method
        many_classes_fewer_parameters tag_receiver wide_recursion pattern
        pattern_operand pattern_default pattern_expression tuple_pattern
        pattern_fewer_parameters boxed_tuple_pattern boxed_tuple_expression
        whole_tuple union_operand union_operand_default union_pattern
        recursive_default recursive_default_and_method recursive_eq
        inherited_default constructor_default partial_method iso_receiver
        weaker_parameter sent_default function_for_a_behavior)
    check_sweep_count("${trace}" _CalledByCodegen "${behaviors}" 20 1000000)
    set(behaviors many_classes untraceable_argument)
    check_sweep_count("${trace}" _CalledByCodegen "${behaviors}" 0 10)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            replaced-local --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(replaced_locals _result _assigned _branch _after _through _after_branch
        _consumed_in_a_branch)
    check_behavior_sweeps("${trace}" _ReplacedLocal "${replaced_locals}" TRUE)
    file(REMOVE "${trace}")
    execute_process(
        COMMAND "${dir}/midbehavior-gc${CMAKE_EXECUTABLE_SUFFIX}"
            consumed-field --ponymaxthreads=1 --ponynoscale
            --ponytracingcategories=actor_behavior,actor_gc
        WORKING_DIRECTORY "${dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    set(consumed_fields _field _with _with_loop _for _destructuring_for
        _object_literal _sent_from_a_tuple)
    check_behavior_sweeps("${trace}" _ConsumedField "${consumed_fields}" FALSE)
    check_behavior_sweeps("${trace}" _ConsumedField "_assigned_again;_parameter"
        TRUE)
    file(REMOVE "${trace}")
endforeach()
