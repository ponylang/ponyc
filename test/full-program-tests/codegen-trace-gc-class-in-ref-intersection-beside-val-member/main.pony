use @pony_exitcode[None](code: I32)

// The union's members have different capabilities, so a value of it is traced
// with the mode for its run-time type. A Both can only be the intersection
// member, so Main's GC has to trace it as mutable. If it doesn't, the GC frees
// the Both's String while Main still holds it, and the Strings that churn
// allocates reuse its memory. OnlyT1 provides T1 but not T2, so no member can
// hold it and it has no mode.

trait T1
trait T2

class Both is (T1 & T2)
  let text: String ref

  new create(text': String) =>
    text = String .> append(text')

class OnlyT1 is T1

actor Main
  let _expected: String val =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"
  var _held: ((T1 ref & T2 ref) | Array[U8] val)
  let _other: T1 = OnlyT1

  new create(env: Env) =>
    _held = Both(_expected)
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
      | let b: Both =>
        @pony_exitcode(if b.text == _expected then 1 else 2 end)
      else
        @pony_exitcode(3)
      end
    end
