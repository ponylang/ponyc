use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Main holds a U32 through a union whose trace tests the run-time type. On a
// platform that tags machine words, the U32 is a tagged pointer, not an
// object, so the trace must not read a descriptor from it.

class Foo
  var x: U64 = 0

class Bar

actor Main
  var _held: (U32 | Foo ref | Bar val) = U32(7)

  new create(env: Env) =>
    next(20)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n > 0 then
      next(n - 1)
    else
      match _held
      | let u: U32 => @pony_exitcode(if u == 7 then 1 else 2 end)
      end
    end
