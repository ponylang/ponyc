use @pony_exitcode[None](code: I32)

// A value of (Any ref & Marker ref) can be a boxed tuple. The box's descriptor
// has no trace function, so Main's GC has to walk the box's elements as mutable
// to trace the String and its contents. If it doesn't, the GC frees them while
// Main still holds the tuple, and the Strings that churn allocates reuse their
// memory.

interface Marker

class Pad

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: (Any ref & Marker ref)

  new create(env: Env) =>
    let s: String ref = String .> append(_expected)
    _held = (s, Pad)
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
      | (let s: String box, let p: Pad box) =>
        @pony_exitcode(if s == _expected then 1 else 2 end)
      else
        @pony_exitcode(3)
      end
    end
