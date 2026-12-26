use @printf[I32](fmt: Pointer[U8] tag, ...)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The two lambda types in each union differ only in a ^, and neither is a
// subtype of the other. So a value is held only through the tuple with its own
// lambda type, and the garbage collector must keep the D of a C ref. _boxed has
// a None member, and the tuples of _in_place are stored in place. Expects
// "held" before the two "final" lines.

class D
  fun _final() => @printf("final\n".cstring())

class C
  let d: D = D

class X
class Box[A: #any*]

actor Main
  var _boxed:
    ( (@{(Box[X iso^]): None}, C ref)
    | (@{(Box[X iso]): None}, C tag)
    | None ) = None
  var _in_place:
    ( (@{(Box[X iso]): None}, C ref)
    | (@{(Box[X iso^]): None}, C tag) )

  new create(env: Env) =>
    _in_place = (@{(x: Box[X iso]) => None}, C)
    _boxed = (@{(x: Box[X iso^]) => None}, C)
    wait(0)

  be wait(n: USize) =>
    @pony_triggergc(@pony_ctx())

    if n < 4 then
      wait(n + 1)
    else
      @printf("held\n".cstring())
    end
