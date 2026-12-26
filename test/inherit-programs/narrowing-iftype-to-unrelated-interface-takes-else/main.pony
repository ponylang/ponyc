// Foo.g calls HasS's f, which returns String rather than U8, only when
// A <: HasS. X1 is not HasS, so Q's inherited g takes the else branch and
// prints 0.
interface val HasU
  fun f(): U8
interface val HasS
  fun f(): String
trait Foo[A: HasU val]
  fun g(x: A): USize =>
    iftype A <: HasS val then
      let y: HasS = x
      y.f().size()
    else
      0
    end
class val X1
  new val create() => None
  fun f(): U8 => 3
class Q is Foo[X1]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Q.g(X1).string())
