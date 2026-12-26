use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
// The program uses Keep[X iso, X iso] and Keep[X iso, X iso^], and the compiler
// finds the first one first. A Two is a T2[X iso, X iso^], with a ^ in one
// place and not in the other. Each tuple holds a Two that the T2 tag member can
// hold too, so code can't read it, and it could be another actor's. The trace
// must not follow its fields, so garbage collection frees each W.

class X

class W
  fun _final() => @pony_exitcode(@pony_get_exitcode() + 1)

trait T2[A, B: #any*]

trait T1[A, B: #any*] is T2[A, B]

class One is T1[X iso, X iso]

class Two is T1[X iso, X iso^]
  let w: W = W

class Keep[A, B: #any*]
  var t: ((U8, T2[A, B] tag) | ((U8 | None), Two ref) | (U16, None)) =
    (U16(1), None)

  new create() => None
  fun ref set(x: T1[A, B] tag) => t = (U8(1), x)

actor Main
  let _env: Env
  let _first: Keep[X iso, X iso] = Keep[X iso, X iso]
  let _holds: Array[Keep[X iso, X iso^]] = _holds.create()
  new create(env: Env) =>
    _env = env
    _first.set(One)
    var i: USize = 0
    while i < 100 do
      let k = Keep[X iso, X iso^]
      k.set(Two)
      _holds.push(k)
      i = i + 1
    end
    collect(3)
  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else
      _env.out.print(@pony_get_exitcode().string())
      @pony_exitcode(0)
    end
