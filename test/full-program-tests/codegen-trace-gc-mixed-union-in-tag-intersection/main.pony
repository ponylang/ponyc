use @pony_exitcode[None](code: I32)

// The union's members have different capabilities, so a value of it is traced
// through its descriptor. Main's GC has to trace the String this way, though
// Any tag alone doesn't trace what the box holds. If it doesn't, the GC frees
// the String while Main still holds it, and the Strings that churn allocates
// reuse its memory.
actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: ((String ref | Array[U8] val) & Any tag)

  new create(env: Env) =>
    let s: String ref = String .> append(_expected)
    _held = s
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
      let u: (String ref | Array[U8] val) = _held
      match u
      | let s: String ref =>
        @pony_exitcode(if s == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
