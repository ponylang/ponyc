# ctest wrapper: check that the checks of a constraint with deeply nested types
# fit in a stack of STACK_KB. A program that uses libponyc can check types on a
# thread with 1 MB of stack. This runs the compiler itself, because the driver
# would raise the limit.
#
# Each alias uses the one before it twice, so T<n> nests 2^n levels deep. The
# types in `class` and `class-of-tuple` nest deeper than GUARD_DEPTH_LIMIT in
# type/guard.c lets a check go. If one of those fails, a refutation there can
# use more stack than DEPTH_REFUTE says. The shapes that apply a capability to
# `B` compile only if the check gets to a definite answer. If one of those has
# an error, the check can have got to GUARD_DEPTH_LIMIT, because its levels
# count for too much. `tuple` and `isect-constraint` can overflow the stack in
# type/subtype.c instead.
#
# Args (passed with -D): PONYC_COMPILER, SHAPE (one of the names below),
# STACK_KB, WORKDIR (a scratch dir the fixture is generated under).

set(_fixture "${WORKDIR}/nested-type-stack-${SHAPE}")
file(REMOVE_RECURSE "${_fixture}")

function(nested_aliases out prefix body count)
    set(_src "type ${prefix}0[X] is ${body}\n")

    foreach(_i RANGE 1 ${count})
        math(EXPR _before "${_i} - 1")
        set(_inner "${prefix}${_before}")
        string(APPEND _src
            "type ${prefix}${_i}[X] is ${_inner}[${_inner}[X]]\n")
    endforeach()

    set(${out} "${_src}" PARENT_SCOPE)
endfunction()

# A type parameter whose constraint is `constraint`, where T@ and V@ stand for
# the outermost aliases of two families with the same `body`. An optional last
# argument is a capability to apply to the type parameter. Writes nothing unless
# `name` is the shape to test.
function(write_nested_type name body count constraint)
    if(NOT name STREQUAL SHAPE)
        return()
    endif()

    nested_aliases(_t T "${body}" ${count})
    nested_aliases(_v V "${body}" ${count})
    string(REGEX REPLACE "([TV])@" "\\1${count}" _constraint "${constraint}")
    set(_param "")

    if(ARGC GREATER 4)
        set(_param "x: B ${ARGV4}")
    endif()

    file(WRITE "${_fixture}/main.pony"
        "class Box[T]\n\n${_t}\n${_v}\nprimitive P\n"
        "  fun f[K: Any #share, B: ${_constraint}](${_param}) => None\n\n"
        "actor Main\n  new create(env: Env) => None\n")
endfunction()

set(_two "(Box[T@[K]] & Box[V@[K]])")
# No type is both of the Box types, because their innermost types differ. So `B`
# can only be a `U8 val`.
set(_apart "((Box[T@[(K, U8)]] ref & Box[V@[(K, U8, U8)]] ref) | U8 val)")
write_nested_type(class "Box[X]" 11 "${_two}")
write_nested_type(class-of-tuple "Box[(X, U8)]" 10 "${_two}")
write_nested_type(class-of-union "Box[(X | None)]" 8 "${_apart}" val)
write_nested_type(tuple "(X, U8)" 7 "${_two}")
write_nested_type(union "(X | None)" 8 "${_two}")
write_nested_type(union-constraint "(X | None)" 8 "T@[K]" val)
write_nested_type(class-constraint "Box[X]" 9 "${_apart}" val)
write_nested_type(isect-constraint "(X & Any)" 8 "T@[K]" val)

if(NOT EXISTS "${_fixture}/main.pony")
    message(FATAL_ERROR "There is no program for the shape '${SHAPE}'")
endif()

execute_process(
    COMMAND sh -c "ulimit -S -s ${STACK_KB} || exit 125; exec \"$0\" \"$@\""
        "${PONYC_COMPILER}" --pass=verify "${_fixture}"
    WORKING_DIRECTORY "${_fixture}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err)

if(_rc EQUAL 125)
    message(FATAL_ERROR
        "Can't set a stack limit of ${STACK_KB} KB. The hard limit has to be "
        "at least that.\n${_err}")
elseif(NOT _rc EQUAL 0)
    message(FATAL_ERROR
        "With ${STACK_KB} KB of stack, the compiler ended with '${_rc}'\n"
        "${_out}${_err}")
endif()
