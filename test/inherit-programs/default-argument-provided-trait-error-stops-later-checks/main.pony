// As default-argument-provided-trait-error-in-class-default, with D.f
// replaced by an object literal that has an error. ponyc reports the error in
// T.d's default and stops, so it doesn't report D's error.
class C
  fun m1(): None => m2()
  fun m2(x: Any val = object val is T end): None => None

trait T
  fun d(y: Any val = U16(1) as Array[U8]): None => None

class D
  fun f(): Any val => object val fun g(): U8 => U16(1) as U8 end

actor Main
  new create(env: Env) => None
