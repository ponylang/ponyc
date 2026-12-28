# Write a package to _dir whose type check needs more than 1 MB of stack: a
# class and an interface that each start a chain of 1500 more, where the check
# of each class against its interface runs inside the check of the pair before
# it.
function(write_deep_type_chain _dir)
    set(_length 1500)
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
