// The tuple literals box with the bare lambda's own type, which is concrete,
// so their bare elements have a field descriptor. The bare elements still
// hold function pointers, with no object header. The Main actor's GC traces
// _held and _nested as each tuple member of their unions, including those with
// an Any val element. The GC must not read a function pointer as if it were an
// object. If the GC does, it loads a descriptor pointer from the function's
// code, and the program crashes.

actor Main
  var _held: ((Any val, U32) | (@{(): None}, U32) | None) = None
  var _nested: (((Any val, U32), U32) | ((@{(): None}, U32), U32) | None) =
    None

  new create(env: Env) =>
    _held = (@{() => None}, U32(7))
    _nested = ((@{() => None}, U32(7)), U32(8))
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then churn(n + 1) end
