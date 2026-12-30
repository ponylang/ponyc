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
        # dispatch_with_default isn't here: it doesn't collect on a target that
        # passes fewer than six arguments in registers.
        set(behaviors count return_nothing build after_another_call dispatch
            inherited_with_default
            return_call return_call_then_read return_loop_then_read
            return_this return_parameter keep_an_object return_none_in_turns
            maybe_return_none maybe_return_none_deep return_this_often
            return_pointer)
        check_behavior_sweeps("${trace}" _DeepRecursion "${behaviors}" TRUE)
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
endforeach()
