use @pony_exitcode[None](code: I32)

// Main sends a Text iso in an element of type (T1 iso & T2 iso), in a tuple in
// a union, to Holder. Holder can match the Text out as iso, so both the send
// and the receive have to trace the Text as mutable. If they don't, a GC in
// either actor can free the Text's String while Holder still holds it, and the
// Strings that churn allocates reuse its memory. Both actors churn, so both GCs
// run.

trait T1
trait T2

class Text is (T1 & T2)
  let s: String ref = String .> append(Exp())
  fun ok(): Bool => s == Exp()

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
  var _held: (((((T1 iso & T2 iso), U8) | None), U32) | None) = None

  be take(v: (((((T1 iso & T2 iso), U8) | None), U32) | None)) =>
    _held = consume v
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 200 then churn(n + 1) else check() end

  fun ref check() =>
    match _held = None
    | ((let t: Text iso, let k: U8), let j: U32) =>
      @pony_exitcode(if t.ok() then 0 else 1 end)
    else
      @pony_exitcode(2)
    end

actor Main
  new create(env: Env) =>
    let t: ((Text iso, U8), U32) = ((recover iso Text end, 1), 7)
    Holder.take(consume t)
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 300 then churn(n + 1) end
