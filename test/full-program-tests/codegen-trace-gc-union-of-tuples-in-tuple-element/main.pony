use @pony_exitcode[None](code: I32)

// Assigning t boxes it with its own type, so its first element, of type
// ((String val, USize) | (String val, U8)), is a pointer to a boxed tuple,
// though _held's type says that element is a (String val, (USize | U8))
// stored inline. Main's GC has to follow that pointer and trace the String. If
// it doesn't, the GC frees the String while Main still holds it, and the
// Strings that churn allocates reuse its memory.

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
  var _held: (((String val, (USize | U8)), U32) | None) = None

  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    let p: ((String val, USize) | (String val, U8)) = (s, USize(1))
    let t: (((String val, USize) | (String val, U8)), U32) = (p, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | ((let s: String val, let k: (USize | U8)), let j: U32) =>
        @pony_exitcode(if s == Exp() then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
