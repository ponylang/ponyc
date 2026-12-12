use @pony_exitcode[None](code: I32)

// Holder[(String ref, USize)] reifies its field as ((String ref, USize) & Any
// tag), a boxed tuple. Main's GC has to trace the String inside it, though Any
// tag alone doesn't trace what the box holds. If it doesn't, the GC frees the
// String while Main still holds it, and the Strings that churn allocates reuse
// its memory.

class Holder[T: Any #alias]
  var h: (T & Any tag)
  new create(x: T) => h = x
  fun get(): this->T => h

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: Holder[(String ref, USize)]

  new create(env: Env) =>
    let s: String ref = String .> append(_expected)
    let t: (String ref, USize) = (s, 1)
    _held = Holder[(String ref, USize)](t)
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
      let t: (String ref, USize) = _held.get()
      @pony_exitcode(if t._1 == _expected then 0 else 1 end)
    end
