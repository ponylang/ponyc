use @pony_exitcode[None](code: I32)

// Assigning t to v boxes it with t's type, so its first element, of type
// ((String val, USize) & Any val), is a pointer to a boxed tuple, though v's
// type says that element is a (String val, USize) stored inline. Main sends v
// to Holder, so both the send and the receive have to follow that pointer and
// trace the String. If they don't, a GC in either actor can free the String
// while Holder still holds it, and the Strings that churn allocates reuse its
// memory. Both actors churn, so both GCs run.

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
  var _held: (((String val, USize), U32) | None) = None

  be take(v: (((String val, USize), U32) | None)) =>
    _held = v
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | ((let s: String val, let k: USize), let j: U32) =>
        @pony_exitcode(if s == Exp() then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end

actor Main
  new create(env: Env) =>
    let s: String val = recover val String .> append(Exp()) end
    let p: (String val, USize) = (s, 1)
    let i: ((String val, USize) & Any val) = p
    let t: (((String val, USize) & Any val), U32) = (i, 7)
    let v: (((String val, USize), U32) | None) = t
    Holder.take(v)
    churn(0)

  be churn(n: USize) =>
    Churn()

    if n < 300 then churn(n + 1) end
