# Write a package to _dir whose type check needs a lot of stack: a class and an
# interface that each start a chain of _length more, where the check of each
# class against its interface runs inside the check of the pair before it. A
# test that needs the check to overflow a stack has to pass a _length that does
# that. With a shorter chain, the test passes whatever stack ponyc or the tool
# has.
function(write_deep_type_chain _dir _length)
    set(_program "")

    foreach(_i RANGE 1 ${_length})
        math(EXPR _next "${_i} + 1")
        string(APPEND _program
            "interface Next${_i}\n  fun next(): Next${_next}\n"
            "class Link${_i}\n  fun next(): Link${_next} => Link${_next}\n")
    endforeach()

    string(APPEND _program
        "interface Next${_next}\nclass Link${_next}\n"
        "actor Main\n  new create(env: Env) =>\n    let n: Next1 = Link1\n")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/main.pony" "${_program}")
endfunction()

# The same with a chain through the parameters of the methods.
function(write_deep_param_chain _dir _length)
    set(_program "")

    foreach(_i RANGE 1 ${_length})
        math(EXPR _next "${_i} + 1")
        string(APPEND _program
            "interface Next${_i}\n  fun put(x: Link${_next})\n"
            "class Link${_i}\n  fun put(x: Next${_next}) => None\n")
    endforeach()

    string(APPEND _program
        "interface Next${_next}\nclass Link${_next}\n"
        "actor Main\n  new create(env: Env) => let x: Next1 = Link1\n")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/main.pony" "${_program}")
endfunction()

# The same with a chain through the constraints of type parameters.
function(write_deep_constraint_chain _dir _length)
    set(_program "")

    foreach(_i RANGE 1 ${_length})
        math(EXPR _next "${_i} + 1")
        string(APPEND _program
            "interface Next${_i}\n  fun next[A: Link${_next}]()\n"
            "class Link${_i}\n  fun next[A: Next${_next}]() => None\n")
    endforeach()

    string(APPEND _program
        "interface Next${_next}\nclass Link${_next}\n"
        "actor Main\n  new create(env: Env) => let x: Next1 = Link1\n")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/main.pony" "${_program}")
endfunction()

# The same with a chain through methods that have an iftype guard.
function(write_deep_guarded_chain _dir _length)
    set(_program "")

    foreach(_i RANGE 1 ${_length})
        math(EXPR _next "${_i} + 1")
        string(APPEND _program
            "interface Next${_i}\n"
            "  fun next[A: Any val](): Any\n"
            "  fun next[A: Any val](): Next${_next} iftype A <: U8\n"
            "class Link${_i}\n"
            "  fun next[A: Any val](): Any => None\n"
            "  fun next[A: Any val](): Link${_next} iftype A <: U8 =>\n"
            "    Link${_next}\n")
    endforeach()

    string(APPEND _program
        "interface Next${_next}\nclass Link${_next}\n"
        "actor Main\n  new create(env: Env) => let x: Next1 = Link1\n")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/main.pony" "${_program}")
endfunction()

# The same with a chain of intersection types: each method of an interface
# comes from another member of the intersection.
function(write_deep_isect_chain _dir _length)
    set(_program "")

    foreach(_i RANGE 1 ${_length})
        math(EXPR _next "${_i} + 1")
        string(APPEND _program
            "interface Next${_i}\n  fun next(): Next${_next}\n"
            "  fun other(): None\n"
            "interface A${_i}\n  fun next(): (A${_next} & B${_next})\n"
            "interface B${_i}\n  fun other(): None\n")
    endforeach()

    string(APPEND _program
        "interface Next${_next}\ninterface A${_next}\ninterface B${_next}\n"
        "actor Main\n  new create(env: Env) => None\n"
        "  fun f(c: (A1 & B1)): Next1 => c\n")
    file(MAKE_DIRECTORY "${_dir}")
    file(WRITE "${_dir}/main.pony" "${_program}")
endfunction()
