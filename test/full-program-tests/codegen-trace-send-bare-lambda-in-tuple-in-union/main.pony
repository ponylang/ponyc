use @pony_exitcode[None](code: I32)

// Main sends a (@{(): None}, U32), whose first element is a bare lambda's
// function pointer, as a value of a union that also has the tuple member
// ((String val, USize), U32). The send and the receive trace the value as
// that member too, whose first element can be a pointer to a boxed tuple. They
// must not read the function pointer as if it were one. If they do, they load
// a descriptor pointer from the function's code, and the program crashes.

actor Holder
  var _held: (((String val, USize), U32) | (@{(): None}, U32) | None) = None

  be take(v: (((String val, USize), U32) | (@{(): None}, U32) | None)) =>
    _held = v
    @pony_exitcode(0)

actor Main
  new create(env: Env) =>
    @pony_exitcode(1)
    let t: (@{(): None}, U32) = (@{() => None}, 7)
    Holder.take(t)
