// _array1 and _array2 can each hold two types that differ only in a ^, one as a
// tag and one as a box. Those are different types, so the tag member can't hold
// an object of the other. The trace has to follow the objects' fields, as in
// _array3, whichever type the program uses first.
//
// The finaliser of each Watched sets a bit, so the output says which ones were
// freed before the program ended: 1 for _array1, 2 for _array2, 4 for _array3.
// That's none, and the exit code is 7 because the last finalisers run when the
// program ends.

use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

class Watched
  let _code: I32

  new create(code: I32) =>
    _code = code

  fun _final() =>
    @pony_exitcode(@pony_get_exitcode() or _code)

trait T1[A: #any*, B]
trait T2[A: #any*, B: #any*]

class C1[A: #any*, B] is T1[A, B]
  let watched: Watched
  new create(code: I32) => watched = Watched(code)

class C2[A: #any*, B: #any*] is T2[A, B]
  let watched: Watched
  new create(code: I32) => watched = Watched(code)

class Other

// Reach finds these types before any other below.
class First
  var c1: (C1[X iso, X iso] | None) = None
  var t1: (T1[X iso, X iso] | None) = None
  var c2: (C2[X iso, X iso] | None) = None
  var t2: (T2[X iso, X iso] | None) = None

actor Main
  let _env: Env
  let _first: First = First

  // The first C1 is the tag.
  let _array1: Array[(C1[X iso, X iso] tag | T1[X iso^, X iso] box)] =
    _array1.create()

  // This can't hold the first C2.
  let _array2: Array[(C2[X iso^, X iso] tag | T2[X iso^, X iso^] box)] =
    _array2.create()

  let _array3: Array[(Other tag | T2[X iso^, X iso^] box)] = _array3.create()

  new create(env: Env) =>
    _env = env
    _array1.push(C1[X iso^, X iso](1))
    _array2.push(C2[X iso^, X iso^](2))
    _array3.push(C2[X iso^, X iso^](4))
    next(3)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    else
      let freed = @pony_get_exitcode()
      @pony_exitcode(0)
      _env.out.print(freed.string())
    end
