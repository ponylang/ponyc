// S declares m itself, so it takes no body from T, but C still takes T's m
// as both T[U8] and T[U32]. S's declaration without a body conflicts with that
// m. Expects only the error about this conflict.
trait T[A: Any val]
  fun m(): String => "t"

trait S is T[U16]
  fun m(): String

class C is (S & T[U8] & T[U32])
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m())
