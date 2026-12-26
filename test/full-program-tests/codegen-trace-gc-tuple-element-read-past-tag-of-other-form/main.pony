use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// At run time a K is an S[X iso] too, so it fits the tag in the first tuple of
// Held. The match can take it out as a val, because a B is never an A. So the
// garbage collector has to keep what the K holds.
class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

trait S[T: #any*]
class K is S[X iso^]
  let x: X
  new create(x': X iso) => x = consume x'

trait A
  fun a()
trait HasB
  fun b()
class B is HasB
  fun b() => None

type Held is ((A val, S[X iso] tag) | (HasB val, K val))

actor Sink
  let _ks: Array[K val] = []

  be take(h: Held) =>
    match h
    | (let b: B val, let k: K val) => _ks.push(k)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for (i, k) in _ks.pairs() do
      if k.x.s == ("payload " + i.string()) then good = good + 1 end
    end

    if good == 20_000 then @pony_exitcode(1) end

actor Main
  new create(env: Env) =>
    use_both_forms(recover val K(X(0)) end, recover val K(X(0)) end)
    let sink = Sink
    let b: B val = recover val B end
    var i: USize = 0

    while i < 20_000 do
      sink.take((b, recover val K(X(i)) end))
      i = i + 1
    end

    sink.collect()

  be use_both_forms(s: S[X iso^] val, k: Any val) =>
    match k
    | let s': S[X iso] val => None
    end
