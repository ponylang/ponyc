// _held's type names no bare type, but a bare lambda is a subtype of
// Pointer[None], so _held can hold a (@{(): None}, U32), whose first element is
// a function pointer with no object header. The Main actor's GC traces _held as
// each tuple member of the union, including ((String val, USize), U32), whose
// first element can be a pointer to a boxed tuple. The GC must not read the
// function pointer as if it were one. If the GC does, it loads a descriptor
// pointer from the function's code, and the program crashes.

actor Main
  var _held: (((String val, USize), U32) | (Pointer[None] tag, U32) | None) =
    None

  new create(env: Env) =>
    let t: (@{(): None}, U32) = (@{() => None}, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then churn(n + 1) end
