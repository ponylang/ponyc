interface HasY
  fun y(): String
trait S[B: HasY val]
  fun bar(a: B): String
trait T2[A: HasY val] is S[A]
  fun bar(a: A): String => a.y()
trait T3[A: HasY val] is T2[A]
interface I2[A: HasY val]
  fun baz(a: A): String => a.y()
