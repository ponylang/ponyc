use @pony_exitcode[None](code: I32)

// Holder[(String val, USize)] reifies its field as
// ((((String val, USize) & Any tag), U32) | None). Code can widen the field
// to (((String val, USize), U32) | None) and match the String out, so Main's
// GC has to trace the String as immutable, though Any tag alone traces only
// the box. If it doesn't, the GC frees the String while Main still holds it,
// and the Strings that churn allocates reuse its memory.

class Holder[T: Any #alias]
  var h: (((T & Any tag), U32) | None)

  new create(x: T) =>
    h = (x, 7)

  fun get(): ((this->T, U32) | None) =>
    h

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: Holder[(String val, USize)]

  new create(env: Env) =>
    let s: String val = recover val String .> append(_expected) end
    _held = Holder[(String val, USize)]((s, 1))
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
      match _held.get()
      | ((let s: String val, let k: USize), let j: U32) =>
        @pony_exitcode(if s == _expected then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
