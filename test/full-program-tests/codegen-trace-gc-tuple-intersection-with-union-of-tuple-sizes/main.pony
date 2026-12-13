use @pony_exitcode[None](code: I32)

// Holder's field has type (T & Any val), with T a tuple whose first element is
// a union of tuples of 2 and 3 elements. The GC traces the field through each
// member of that union, so for each it has to check the element's number of
// fields first. If it doesn't, tracing the 2-element tuple as the 3-element
// one reads the USize 4096 as a pointer, and the program crashes.
class Holder[T: Any val]
  var held: (T & Any val)

  new create(t: T) =>
    held = t

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

actor Main
  let _h: Holder[(((USize, String val) | (U8, U8, String val)), U32)]

  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    _h = Holder[(((USize, String val) | (U8, U8, String val)), U32)](
      ((USize(4096), s), 7))
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then churn(n + 1) else check() end

  fun check() =>
    match _h.held
    | ((let k: USize, let s: String val), let j: U32) =>
      @pony_exitcode(if s == Exp() then 0 else 1 end)
    else
      @pony_exitcode(2)
    end
