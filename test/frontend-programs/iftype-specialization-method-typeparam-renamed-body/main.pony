use @pony_exitcode[None](code: I32)

interface val HasMin
  new val min_value()

primitive Example
  fun check[A: HasMin](): I32 => 10
  fun check[B: HasMin](): I32 iftype B <: U8 =>
    B.min_value().i32() + 42

actor Main
  new create(env: Env) =>
    // U8 satisfies the guard: specialized body uses B as U8, returns 42.
    // U16 fails the guard: default body returns 10.
    // Sum is 52.
    @pony_exitcode(Example.check[U8]() + Example.check[U16]())
