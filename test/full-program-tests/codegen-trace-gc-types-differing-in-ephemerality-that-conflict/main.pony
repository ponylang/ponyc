// Each array can hold two types that are one type at run time, one as a tag and
// one as a box. A trace can't tell them apart. The type that the program uses
// first decides, and here that's a T1[X iso, X iso] or T2[X iso, X iso], as the
// first C1 or C2 is. So the trace has to find what the objects reference.
//
// If garbage collection frees a Watched while Main runs, its finaliser changes
// the exit code. A match can't take the objects out of the arrays as a box,
// because it can't tell the two types apart either.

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
    if @pony_get_exitcode() == 0 then
      @pony_exitcode(_code)
    end

trait T1[A, B]
trait T2[A, B]

class C1[A, B] is T1[A, B]
  let watched: Watched = Watched(2)

class C2[A, B] is T2[A, B]
  let watched: Watched = Watched(3)

// Reach finds these types before any other below.
class First
  var c1: (C1[X iso, X iso] | None) = None
  var t1: (T1[X iso, X iso] | None) = None
  var c2: (C2[X iso, X iso] | None) = None
  var t2: (T2[X iso, X iso] | None) = None

actor Main
  let _first: First = First

  // The first C1 is the tag.
  let _array1: Array[(C1[X iso, X iso] tag | T1[X iso^, X iso] box)] =
    _array1.create()

  // This can't hold the first C2.
  let _array2: Array[(C2[X iso^, X iso] tag | T2[X iso^, X iso^] box)] =
    _array2.create()

  new create(env: Env) =>
    _array1.push(C1[X iso^, X iso])
    _array2.push(C2[X iso^, X iso^])
    next(3)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    elseif @pony_get_exitcode() == 0 then
      @pony_exitcode(1)
    end
