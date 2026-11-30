// S provides T as T[U8] and T[U16] but declares m() itself, so S takes no
// body from T. C1 takes T's m() only as T[U32], and C2 only as T[U8] through
// U. Expects "t t".
trait T[A: Any val]
  fun m(): String => "t"

trait S is (T[U8] & T[U16])
  fun m(): String

trait U is T[U8]

class C1 is (S & T[U32])
  new create() => None

class C2 is (S & U)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C1.m() + " " + C2.m())
