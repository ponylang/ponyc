use @pony_exitcode[None](code: I32)

// Assigning t boxes it with its own type, ((String iso, String iso), U32), so
// the box holds the inner tuple inline, though the field's type gives that
// element the type (T tag | Any iso). A tuple can't provide the trait T, so
// the inner tuple can only be the Any iso member, and code can match a String
// out of it as iso. So Main's garbage collector has to trace the Strings
// inside that inline tuple. If it doesn't, the garbage collector frees them
// while Main still holds them, and the Strings that churn allocates reuse
// their memory.

trait T
  fun t(): U8

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (((T tag | Any iso), U32) | None)

  new create(env: Env) =>
    let s: String iso = recover iso String .> append(_expected) end
    let e: String iso = recover iso String end
    let t: ((String iso, String iso), U32) = ((consume s, consume e), 7)
    _held = consume t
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
      match (_held = None)
      | ((let s: String iso, _), _) =>
        @pony_exitcode(if (consume s) == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
