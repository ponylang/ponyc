use @pony_exitcode[None](code: I32)

// Main sends a String iso in an element of type (String iso & Any tag), in a
// tuple in a union, to Holder. Holder can widen the value and consume the
// String out, so both the send and the receive have to trace the String as
// mutable, though Any tag alone traces the String only as opaque, which leaves
// its contents untraced. If they don't, a GC in either actor can free the
// String's contents while Holder still holds it, and the Strings that churn
// allocates reuse its memory. Both actors churn, so both GCs run.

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

actor Holder
  var _held: (((((String iso & Any tag), U8) | None), U32) | None) = None

  be take(v: (((((String iso & Any tag), U8) | None), U32) | None)) =>
    _held = consume v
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

actor Main
  new create(env: Env) =>
    let s: String iso = recover iso String .> append(Exp()) end
    let t: ((String iso, U8), U32) = ((consume s, 1), 7)
    let v: (((((String iso & Any tag), U8) | None), U32) | None) = consume t
    Holder.take(consume v)
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 300 then churn(n + 1) end
