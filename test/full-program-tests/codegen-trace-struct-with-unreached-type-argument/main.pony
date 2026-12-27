// S5[X iso] and NullablePointer[S5[X iso]] are only in the types of the fields
// of a Hold[X iso^], and reach has no type for either of them. To trace the
// fields, ponyc generates tests that tell them apart from the structs that the
// program does make. The garbage collector must find each D through the first
// tuple of its union. Expects "held" before the four "final" lines.
use @printf[I32](fmt: Pointer[U8] tag, ...)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

class X

class D
  fun _final() => @printf("final\n".cstring())

struct S2[A: Any #any]
  let d: (D | None) = None

struct S5[A: Any #any*]
  let d: D = D

class Hold[A: Any #any*]
  let p: ((U8, NullablePointer[S5[X tag]] val) |
    (U8, NullablePointer[S5[A!]] tag))
  let s: ((U8, S5[X tag] val) | (U8, S5[A!] tag))

  new create() =>
    p = (U8(1), recover val NullablePointer[S5[X tag]](S5[X tag]) end)
    s = (U8(1), recover val S5[X tag] end)

actor Main
  let _h1: Hold[X iso] = Hold[X iso]
  let _h2: Hold[X iso^] = Hold[X iso^]
  let _p: NullablePointer[S2[X iso]] ref = NullablePointer[S2[X iso]].none()
  let _s: S2[X iso] ref = S2[X iso]

  new create(env: Env) =>
    wait(0)

  be wait(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n < 4 then
      wait(n + 1)
    else
      @printf("held\n".cstring())
    end
