// U.m2's default argument has an `as` that can't succeed, and ponyc checks
// that default when it types m1's call to m2. The call's argument calls G's
// constructor with too many arguments. ponyc reports the `as` error and
// stops, so it doesn't report the constructor call's error.
class G[A]
  new create(x: A) => None

trait U
  fun m1(): None =>
    m2(G(1, 2))
  fun m2(a: Any val, x: Any val = U16(1) as Array[U8]): None => None

actor Main
  new create(env: Env) => None
