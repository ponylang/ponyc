use @pony_exitcode[None](code: I32)

// Assigning t boxes it with its own type, ((String val, USize), U32), so the
// box holds the inner tuple inline, though the field's type gives that element
// the type (T tag | (Any val & I val)). A tuple can't provide the trait T, so
// the inner tuple can only be the intersection member, and code can match the
// String out of it. So Main's garbage collector has to trace the String inside
// that inline tuple. If it doesn't, the garbage collector frees the String
// while Main still holds it, and the Strings that churn allocates reuse its
// memory.

trait T
  fun t(): U8

interface I

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (((T tag | (Any val & I val)), U32) | None)

  new create(env: Env) =>
    let s: String val = recover val String .> append(_expected) end
    let t: ((String val, USize), U32) = ((s, 1), 7)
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
