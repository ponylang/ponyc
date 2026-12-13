use @pony_exitcode[None](code: I32)

// Assigning t boxes it with its own type, ((String val, USize), U32), so the
// box holds the inner tuple inline, though the field's element type is the
// union (P | None), where P is an alias for a tuple. Main's GC has to trace
// the String inside that inline tuple. If it doesn't, the GC frees the String
// while Main still holds it, and the Strings that churn allocates reuse its
// memory.

type P is (String val, USize)

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (((P | None), U32) | None)

  new create(env: Env) =>
    let s: String val = recover val String .> append(_expected) end
    let t: (P, U32) = ((s, 1), 7)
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
        @pony_exitcode(if s == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
