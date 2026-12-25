use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The type arguments of G differ only in ^, so the program takes the fallback
// in tracing (takes_fallback in gentrace.c). The struct in Holder's tuple has
// no type descriptor in its memory. Its trace must keep the String alive.

class X
class G[A]

struct S
  let s: String
  new create(i: USize) => s = "payload " + i.string()

class Holder
  let h: ((S ref, U8) | None)
  new create(i: USize) => h = (S(i), 1)

actor Sink
  let _out: OutStream
  let _kept: Array[Holder] = []

  new create(out: OutStream) => _out = out

  be take(h: Holder iso) => _kept.push(consume h)

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for (i, k) in _kept.pairs() do
      match k.h
      | (let s: S ref, let n: U8) =>
        if s.s == ("payload " + i.string()) then good = good + 1 end
      end
    end

    _out.print(good.string() + " good")

actor Main
  new create(env: Env) =>
    use_args(recover val G[X iso] end, recover val G[X iso^] end)
    let sink = Sink(env.out)

    var i: USize = 0

    while i < 20_000 do
      sink.take(recover Holder(i) end)
      i = i + 1
    end

    sink.collect()

  be use_args(a: G[X iso] val, b: G[X iso^] val) => None
