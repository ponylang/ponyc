// The condition can't run, but the _init and _final of the primitive in it still
// do: 1 + 2 + 4.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

primitive Exit
  fun add(n: I32) =>
    @pony_exitcode(@pony_get_exitcode() + n)

trait Final
  fun _final() => Exit.add(4)

actor Main
  new create(env: Env) =>
    repeat
      Exit.add(2)
      break
    until
      let literal = object is Final
        fun _init() => Exit.add(1)
        fun check(): Bool => true
      end
      literal.check()
    end
