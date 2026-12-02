// U.m2's default argument has an ordinary type error, and ponyc checks that
// default when it types m1's call to m2. ponyc reports that error and goes on
// to report D's error.
trait U
  fun m1(): None => m2()
  fun m2(x: U8 = "s"): None => None

class D
  fun g(): U8 => "later"

actor Main
  new create(env: Env) => None
