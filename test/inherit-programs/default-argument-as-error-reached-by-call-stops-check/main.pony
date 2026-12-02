// U.m2's default argument has an `as` that can't succeed, and ponyc checks
// that default when it types m1's call to m2. ponyc reports that error and
// stops, so it doesn't report D's error.
trait U
  fun m1(): None => m2()
  fun m2(x: Any val = U16(1) as Array[U8]): None => None

class D
  fun g(): U8 => "later"

actor Main
  new create(env: Env) => None
