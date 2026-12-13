use @pony_exitcode[None](code: I32)

// _held holds a (@{(): None}, Any val): its first element is a bare lambda's
// function pointer, which the GC must skip, and its second is a String, which
// the GC must trace. If the GC skips the String too, it frees the String while
// the Main actor still holds it, and the Strings that churn allocates reuse its
// memory.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor Main
  var _held: ((Any val, Any val) | (Pointer[None] tag, Any val) | None) = None

  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    let t: (@{(): None}, Any val) = (@{() => None}, s)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | (_, let s: String val) =>
        @pony_exitcode(if s == Exp() then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
