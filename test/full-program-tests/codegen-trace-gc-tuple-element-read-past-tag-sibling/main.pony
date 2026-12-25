use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The first elements tell the two members of each message apart, so code can
// read a G out of the second member although the first holds a G tag. The
// receiver must then trace the G's fields. The type arguments of G differ
// only in ^, so the program takes the fallback in tracing (takes_fallback in
// gentrace.c).

class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

class G[A]
  let x: X
  new create(x': X iso) => x = consume x'

type IsoMsg is ((U8, G[X iso] tag) | (U16, G[X iso^] iso))
type ValMsg is ((U8, G[X iso] tag) | (U16, G[X iso^] val))

actor Sink
  let _out: OutStream
  let _isos: Array[G[X iso^] iso] = []
  let _vals: Array[G[X iso^] val] = []

  new create(out: OutStream) => _out = out

  be take_iso(m: IsoMsg) =>
    match consume m
    | (let n: U16, let g: G[X iso^] iso) => _isos.push(consume g)
    end

  be take_val(m: ValMsg) =>
    match m
    | (let n: U16, let g: G[X iso^] val) => _vals.push(g)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for i in _isos.keys() do
      try if _isos(i)?.x.s == _text(i) then good = good + 1 end end
    end

    for (i, g) in _vals.pairs() do
      if g.x.s == _text(i) then good = good + 1 end
    end

    _out.print(good.string() + " good")

  fun _text(i: USize): String =>
    "payload " + i.string()

actor Main
  new create(env: Env) =>
    let sink = Sink(env.out)

    var i: USize = 0

    while i < 20_000 do
      sink.take_iso((U16(1), recover iso G[X iso^](X(i)) end))
      sink.take_val((U16(1), recover val G[X iso^](X(i)) end))
      i = i + 1
    end

    sink.collect()
