use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)

// A value of ((String ref, USize) & Any tag) is a boxed tuple. Main's GC has
// to trace the String inside it, though Any tag alone traces nothing. If it
// doesn't, the GC frees the String and later allocations reuse its memory.

actor Main
  let _expected: String val = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: ((String ref, USize) & Any tag)

  new create(env: Env) =>
    let s: String ref = String .> append(_expected)
    let t: (String ref, USize) = (s, 1)
    _held = t
    @pony_triggergc(@pony_ctx())
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then
      @pony_triggergc(@pony_ctx())
      churn(n + 1)
    else
      let t: (String ref, USize) = _held
      @pony_exitcode(if t._1 == _expected then 0 else 1 end)
    end
