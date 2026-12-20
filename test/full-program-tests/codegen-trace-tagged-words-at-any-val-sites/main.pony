use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// The program boxes a (E val, U64), so an Any val site's trace tests whether
// its value is a boxed tuple. A U32 or a Bool held as an Any val can be a
// tagged pointer, which has no descriptor, so the trace must skip it before it
// reads one. Main keeps words in an Array[Any val] across garbage collections
// and sends a U32 to Recv as a plain Any val.

class val E
  let n: U64
  new val create(n': U64) => n = n'

actor Recv
  var _held: Any val = None
  let _main: Main

  new create(main: Main) =>
    _main = main

  be take(x: Any val) =>
    _held = x
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    match _held
    | let u: U32 => _main.received(u == 42)
    else
      _main.received(false)
    end

actor Main
  let _held: Array[Any val] = Array[Any val]
  var _rounds: USize = 0
  var _sent: Bool = false

  new create(env: Env) =>
    _held.push((E(7), U64(8)))
    _held.push(U32(42))
    _held.push(true)
    _held.push(U8(9))
    churn()

  be churn() =>
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else Recv(this).take(U32(42)) end

  be received(ok: Bool) =>
    let kept =
      try
        (_held(0)? as (E, U64))._1.n == 7
      else
        false
      end
    let words =
      try
        ((_held(1)? as U32) == 42) and (_held(2)? as Bool) and
          ((_held(3)? as U8) == 9)
      else
        false
      end
    @pony_exitcode(if ok and kept and words then 1 else 2 end)
