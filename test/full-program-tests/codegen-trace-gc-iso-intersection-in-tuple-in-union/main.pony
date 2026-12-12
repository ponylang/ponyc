use @pony_exitcode[None](code: I32)

// Main holds a String iso in an element of type (String iso & Any tag), in a
// tuple in a union. Code can widen the field and consume the String out, so
// Main's GC has to trace the String as mutable, though Any tag alone traces the
// String only as opaque, which leaves its contents untraced. If it doesn't, the
// GC frees the String's contents while Main still holds it, and the Strings
// that churn allocates reuse its memory.

primitive Churn
  fun apply() =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor Main
  var _held: (((((String iso & Any tag), U8) | None), U32) | None) = None

  new create(env: Env) =>
    let s: String iso = recover iso String .> append(Exp()) end
    let t: ((String iso, U8), U32) = ((consume s, 1), 7)
    _held = consume t
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 200 then churn(n + 1) else check() end

  fun ref check() =>
    let w: ((((String iso, U8) | None), U32) | None) = _held = None
    match consume w
    | ((let s: String iso, let k: U8), let j: U32) =>
      @pony_exitcode(if s == Exp() then 0 else 1 end)
    else
      @pony_exitcode(2)
    end
