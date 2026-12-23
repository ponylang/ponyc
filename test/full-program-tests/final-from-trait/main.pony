// C and D run the _final that is written in Named, and Own runs its own.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

primitive Add
  fun apply(n: I32) => @pony_exitcode(@pony_get_exitcode() + n)

trait Named
  fun _final() => Add(1)

trait Sub is Named

class C is Named
class D is Sub
class Own is Named
  fun _final() => Add(10)

actor Main
  new create(env: Env) =>
    C
    D
    Own
