use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The first elements tell the two members of a message apart, so code can read
// a G iso out of the second member although the first holds the same G as a
// tag. The receiver must then trace the G's fields. Elsewhere in the program,
// the type arguments of G differ only in ^, so the program takes the fallback
// in tracing (takes_fallback in gentrace.c).

class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

class G[A]
  let x: X
  new create(x': X iso) => x = consume x'

type Msg is (((U8, G[X iso] tag), U8) | ((U16, G[X iso] iso), U8))

actor Sink
  let _out: OutStream
  let _same: Array[G[X iso] iso] = []

  new create(out: OutStream) => _out = out

  be take(m: Msg) =>
    match consume m
    | ((let n: U16, let g: G[X iso] iso), let k: U8) => _same.push(consume g)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for i in _same.keys() do
      try if _same(i)?.x.s == _text(i) then good = good + 1 end end
    end

    _out.print(good.string() + " good")

  fun _text(i: USize): String =>
    "payload " + i.string()

actor Main
  new create(env: Env) =>
    other(recover val G[X iso^](X(0)) end)
    let sink = Sink(env.out)

    var i: USize = 0

    while i < 20_000 do
      sink.take(((U16(1), recover iso G[X iso](X(i)) end), U8(2)))
      i = i + 1
    end

    sink.collect()

  be other(g: G[X iso^] val) => None
