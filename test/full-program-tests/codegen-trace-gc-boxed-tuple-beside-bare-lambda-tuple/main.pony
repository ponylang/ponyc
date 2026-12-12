use @pony_exitcode[None](code: I32)

// _held's first element holds a pointer to a boxed (String val, USize). _bare
// holds a (@{(): None}, U32), whose first element is a bare lambda's function
// pointer, which has no descriptor, so the GC must skip that element. It tells
// the two apart by the box's tuple type, so the String in _held must still be
// traced, though _held's type names Pointer[None], which a bare lambda is a
// subtype of. If it isn't, the GC frees the String while the Main actor still
// holds it, and the Strings that churn allocates reuse its memory.

primitive Churn
  fun apply() =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor Main
  var _held: ((((String val, USize) | None), U32) | (Pointer[None] tag, U32)
    | None) = None
  var _bare: (((String val, USize), U32) | (@{(): None}, U32) | None) = None

  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    let e: ((String val, USize) | None) = (s, 3)
    let t: (((String val, USize) | None), U32) = (e, 7)
    _held = t
    let b: (@{(): None}, U32) = (@{() => None}, 7)
    _bare = b
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | ((let s: String val, let u: USize), let k: U32) =>
        @pony_exitcode(if s == Exp() then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
