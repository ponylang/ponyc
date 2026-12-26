// `Both` gets a body for each method from two traits, so it has none and takes
// only the signatures. For `U8`, the specialization in `Special` replaces the
// unguarded method, and a call through `Both` can omit the argument because the
// specialization has a default argument. The one that runs is C's own. Expects
// 7 for each call.
trait val Value
  fun value(): U32

trait Special[A]
  fun number(x: U32 = 1): U32 => x
  fun number(x: U32 = 2): U32 iftype A <: U8 => x

  fun literal(x: Value = object val is Value fun value(): U32 => 1 end): U32 =>
    x.value()

  fun literal(x: Value = object val is Value fun value(): U32 => 2 end): U32
    iftype A <: U8
  =>
    x.value()

trait Plain
  fun number(x: U32 = 2): U32 => x

  fun literal(x: Value = object val is Value fun value(): U32 => 2 end): U32 =>
    x.value()

trait Both is (Special[U8] & Plain)

trait Inherits is Both

class C is Inherits
  new create() => None
  fun number(x: U32 = 7): U32 => x

  fun literal(x: Value = object val is Value fun value(): U32 => 7 end): U32 =>
    x.value()

actor Main
  new create(env: Env) =>
    let both: Both = C
    let inherits: Inherits = C
    env.out.print(both.number().string())
    env.out.print(both.literal().string())
    env.out.print(inherits.number().string())
    env.out.print(inherits.literal().string())
