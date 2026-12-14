use @pony_exitcode[None](code: I32)

// Main sends Receiver a union whose tuple member holds a NullablePointer[S],
// then drops its own references. Main's GC must count the S and its String as
// sent, and Receiver's GC must trace them. If either GC skips the S, a GC
// frees the S and its String while Receiver still reaches them, and the
// Strings that churn allocates reuse their memory.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S
  var s: String ref = String .> append(Exp())

actor Receiver
  var _held: ((NullablePointer[S] val, U32) | None) = None

  new create() =>
    None

  be take(x: ((NullablePointer[S] val, U32) | None)) =>
    _held = x

  be check(main: Main) =>
    let code: I32 =
      match _held
      | (let p: NullablePointer[S] val, _) =>
        try
          if p()?.s == Exp() then 0 else 1 end
        else
          3
        end
      else
        2
      end
    main.done(code)

actor Main
  let _r: Receiver = Receiver

  new create(env: Env) =>
    _r.take((recover val NullablePointer[S](S) end, U32(7)))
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
      _r.check(this)
    end

  be done(code: I32) =>
    @pony_exitcode(code)
