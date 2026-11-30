// T[A].m() builds a T[Array[A] val] literal only when A is Stringable. C is
// T[U8], which takes that branch and prints "n"; D is T[Array[U8] val], which
// takes the else branch and prints "other". The iftype is decided separately
// for C and D, and the literal makes one class, used with C's A = U8.
trait T[A: Any val]
  fun n(): String => "n"
  fun m(): String => iftype A <: Stringable val then (object val is T[Array[A] val] end).n() else "other" end
class val C is T[U8]
  new val create() => None
class val D is T[Array[U8] val]
  new val create() => None
actor Main
  new create(env: Env) => env.out.print(C.m() + " " + D.m())
