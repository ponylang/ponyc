use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// G is used with X iso and with X iso^, so the program takes the fallback in
// tracing (takes_fallback in gentrace.c). A K is an S[X iso] at run time. Main
// sends each K as the second element of a Held, beside a B. The other tuple
// type in Held has a K tag in that place. A match on a B takes the K out as an
// S[X iso] val, so Sink's trace has to follow the K's fields.
//
// The exit code is 1 if every payload is still right, 7 if no K arrived, and 9
// if a payload is wrong or missing.

class X
  let s: String
  new iso create(i: USize) => s = "payload " + i.string()

class G[T]
interface S[T]
  fun payload(): String
  fun f(): G[T] val
class K
  let x: X
  new create(x': X iso) => x = consume x'
  fun payload(): String => x.s
  fun f(): G[X iso^] val => recover G[X iso^] end

trait A
  fun a()
trait HasB
  fun b()
class B is HasB
  fun b() => None

type Held is ((A val, K tag) | (HasB val, S[X iso] val))

actor Sink
  let _ks: Array[S[X iso] val] = []

  be take(h: Held) =>
    match h
    | (let b: B val, let k: S[X iso] val) => _ks.push(k)
    end

  be collect() =>
    @pony_triggergc(@pony_ctx())
    check()

  be check() =>
    var good: USize = 0

    for (i, k) in _ks.pairs() do
      if k.payload() == ("payload " + i.string()) then good = good + 1 end
    end

    if good == 20_000 then @pony_exitcode(1) else @pony_exitcode(if _ks.size() == 0 then 7 else 9 end) end

actor Main
  new create(env: Env) =>
    use_both_forms(recover val K(X(0)) end, recover val K(X(0)) end)
    let sink = Sink
    let b: B val = recover val B end
    var i: USize = 0

    while i < 20_000 do
      let a: Any val = recover val K(X(i)) end
      match a
      | let s: S[X iso] val => sink.take((b, s))
      end
      i = i + 1
    end

    sink.collect()

  be use_both_forms(s: S[X iso^] val, k: Any val) =>
    match k
    | let s': S[X iso] val => None
    end
