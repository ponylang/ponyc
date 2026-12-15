use @pony_exitcode[None](code: I32)

// u's type names no bare type, but a bare lambda is a subtype of Pointer[None],
// so u can hold a (@{(): None}, U32), whose first element is a function pointer
// with no object header. Main sends u, so the send and the receive trace it as
// each tuple member of the union, including ((String val, USize), U32), whose
// first element can be a pointer to a boxed tuple. They must not read the
// function pointer as if it were one. If they do, they load a descriptor
// pointer from the function's code, and the program crashes.

actor Holder
  var _held: (((String val, USize), U32) | (Pointer[None] tag, U32) | None) =
    None

  be take(v: (((String val, USize), U32) | (Pointer[None] tag, U32) | None)) =>
    _held = v
    @pony_exitcode(0)

actor Main
  new create(env: Env) =>
    @pony_exitcode(1)
    let t: (@{(): None}, U32) = (@{() => None}, 7)
    let u: (((String val, USize), U32) | (Pointer[None] tag, U32) | None) = t
    Holder.take(u)
