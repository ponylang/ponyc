use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

primitive Record
  fun apply(bit: I32) => @pony_exitcode(@pony_get_exitcode() or bit)

class D
  new create() => None
  fun v(): U8 ? => error
  fun dispose() => Record(1)

primitive P
  // An error in a with body in a default calls dispose.
  fun f(a: U8 = try with d = D do d.v()? end else 0 end): U8 => a

  // An error in an else clause in a default runs the then clause.
  fun h(a: U8 = try (try D.v()? else error then Record(2) end) else 0 end)
    : U8
  =>
    a

actor Main
  new create(env: Env) =>
    // Each cleanup sets one bit of the exit code: 1 for dispose and 2 for the
    // then clause. The shift moves the bits of the partial applications to 4
    // and 8, and the direct calls then set 1 and 2 again.
    let g = P~f()
    g()
    let k = P~h()
    k()
    @pony_exitcode(@pony_get_exitcode() << 2)
    P.f()
    P.h()
