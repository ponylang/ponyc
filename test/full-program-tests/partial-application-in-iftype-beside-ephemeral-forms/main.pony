// The lambda's receiver is a J, so its code can also call the f of an OnlyJ,
// which has no default argument. The two types of OnlyJ differ only in a `^`,
// but they have the same f. So no OnlyJ is ever the receiver, and it isn't an
// error.
trait val I
  fun f(x: U32 = 1): U32

trait val J
  fun f(x: U32): U32

class val Both is (I & J)
  new val create() => None
  fun f(x: U32 = 4): U32 => x

class val OnlyJ[A: Any #any*] is J
  new val create() => None
  fun f(x: U32): U32 => x

class Cell[A: Any #any*]
  new create() => None
  fun v(): U32 => 0

primitive P
  fun g[X: I val](x: X): U32 =>
    iftype X <: J val then
      (x~f())()
    else
      0
    end

actor Main
  new create(env: Env) =>
    let j: J = OnlyJ[String iso]
    let k: J = OnlyJ[String iso^]
    env.out.print(P.g[Both](Both).string() + " " + (j.f(2) + k.f(2)).string())
    env.out.print((Cell[String iso].v() + Cell[String iso^].v()).string())
