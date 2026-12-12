use @pony_exitcode[None](code: I32)

// A value of the union can be a boxed tuple, so it is traced through its
// descriptor. Main's GC has to trace the String inside the tuple, though Any
// tag alone doesn't trace what the box holds. If it doesn't, the GC frees the
// String while Main still holds it, and the Strings that churn allocates reuse
// its memory.
actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (((String ref, USize) | None) & Any tag)

  new create(env: Env) =>
    let s: String ref = String .> append(_expected)
    let t: ((String ref, USize) | None) = (s, 1)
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
      let u: ((String ref, USize) | None) = _held
      match u
      | (let s: String ref, let k: USize) =>
        @pony_exitcode(if s == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
