// The type argument rules out the longer method of the intersection.
interface val I1
  fun f[A: (U8 | U16)](x: A, b: U8 = 0): String

interface val I2
  fun f[A: Any val](x: A): String

class val K
  new val create() => None
  fun f[A: Any val](x: A, b: U8 = 1): String => b.string()

primitive P
  fun apply(u: (I1 & I2), s: String): String => u.f(s)
  fun other(u: (I2 & I1), s: String): String => u.f(s)

actor Main
  new create(env: Env) => env.out.print(P(K, "s") + P.other(K, "s"))
