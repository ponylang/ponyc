use @pony_exitcode[None](code: I32)

// Assigning t boxes it with its own type, so its first element, of type
// ((String val, USize) & Any val), is a pointer to a boxed tuple, though
// _held's type says that element is a (String val, USize) stored inline.
// Main's GC has to follow that pointer and trace the String. If it doesn't,
// the GC frees the String while Main still holds it, and the Strings that
// churn allocates reuse its memory.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor Main
  var _held: (((String val, USize), U32) | None) = None

  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    let p: (String val, USize) = (s, 1)
    let i: ((String val, USize) & Any val) = p
    let t: (((String val, USize) & Any val), U32) = (i, 7)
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
      | ((let s: String val, let k: USize), let j: U32) =>
        @pony_exitcode(if s == Exp() then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
