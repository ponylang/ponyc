// The object literal in U.m2's default argument has an error, and ponyc
// checks that default when it types m1's call to m2. ponyc reports the
// literal's error and stops, so it doesn't report D's error.
trait U
  fun m1(): None => m2()
  fun m2(x: Any val = object val fun f(): U8 => "x" end): None => None

class D
  fun g(): U8 => "later"

actor Main
  new create(env: Env) => None
