"""
The guard `X <: String` also bounds Y, because Y's constraint is X. So a method
with this guard can return a Y where the interface returns a String, both in an
override and in a conversion. The type argument of the interface bounds Y too.
"""

interface val Pick[A: Any val]
  fun pick[X: A, Y: X](y: Y): String iftype X <: String
  fun pick[X: A, Y: X](y: Y): (Y | String)

interface val Same[A: Any val] is Pick[A]
  fun pick[X: A, Y: X](y: Y): Y iftype X <: String
  fun pick[X: A, Y: X](y: Y): (Y | String)

class val Echo[A: Any val]
  new val create() => None
  fun pick[X: A, Y: X](y: Y): Y iftype X <: String => y
  fun pick[X: A, Y: X](y: Y): (Y | String) => "default"

primitive Convert
  fun apply[A: Any val](e: Echo[A]): Pick[A] => e

// The guard alone only makes Y a (U8 | None). The constraint of X makes it an A.
interface val Counter[A: Any val]
  fun number[X: A, Y: X](y: Y): A iftype X <: (U8 | None)
  fun number[X: A, Y: X](y: Y): Any val

class val Digit[A: Any val]
  new val create() => None
  fun number[X: A, Y: X](y: Y): Y iftype X <: (U8 | None) => y
  fun number[X: A, Y: X](y: Y): Any val => "default"

primitive ToCounter
  fun apply[A: Any val](d: Digit[A]): Counter[A] => d

// Only the guard names A.
interface val Limit[A: Any val]
  fun limit[X: Any val, Y: X](y: Y): A iftype X <: A
  fun limit[X: Any val, Y: X](y: Y): Any val

class val Bounded[A: Any val]
  new val create() => None
  fun limit[X: Any val, Y: X](y: Y): Y iftype X <: A => y
  fun limit[X: Any val, Y: X](y: Y): Any val => "default"

primitive ToLimit
  fun apply[A: Any val](b: Bounded[A]): Limit[A] => b

// The result has the method's own type parameter as its type argument.
interface val Chain[A: Any val]
  fun link[X: A, Y: X](y: Y): Chain[Y] iftype X <: String
  fun link[X: A, Y: X](y: Y): (Chain[Y] | None)
  fun name(): String

class val Loop[A: Any val]
  new val create() => None
  fun link[X: A, Y: X](y: Y): Loop[Y] iftype X <: String => Loop[Y]
  fun link[X: A, Y: X](y: Y): (Loop[Y] | None) => None
  fun name(): String => "loop"

trait val Numbered
  fun number(): U8

// Where Shown's guard holds, both methods of Mixed return a Stringable.
interface val Shown
  fun show[X: Any val, Y: X](y: Y): Stringable val iftype X <: Stringable val
  fun show[X: Any val, Y: X](y: Y): Any val
  fun shown(): String

class val Mixed
  new val create() => None
  fun show[X: Any val, Y: X](y: Y): Y iftype Y <: Numbered => y
  fun show[X: Any val, Y: X](y: Y): (Y | Stringable val) => y
  fun shown(): String => "mixed"

// Where Tested's guard holds, only the first method of Yes can be chosen.
interface val Tested
  fun test[X: Any val, Y: X](y: Y): U8
    iftype Y <: Numbered and X <: Stringable val
  fun test[X: Any val, Y: X](y: Y): Any val
  fun tested(): String

class val Yes
  new val create() => None
  fun test[X: Any val, Y: X](y: Y): U8 iftype Y <: Stringable val => 1
  fun test[X: Any val, Y: X](y: Y): Any val => y
  fun tested(): String => "yes"

actor Main
  new create(env: Env) =>
    let same: Same[(String | U8)] = Echo[(String | U8)]
    env.out.print("override " + same.pick[String, String]("a"))

    let pick = Convert[(String | U8)](Echo[(String | U8)])
    env.out.print("conversion " + pick.pick[String, String]("b"))

    match pick.pick[(String | U8), U8](3)
    | let s: String => env.out.print("other " + s)
    | let n: U8 => env.out.print("number " + n.string())
    end

    let number = ToCounter[U8](Digit[U8])
    match number.number[U8, U8](4)
    | let n: U8 => env.out.print("number " + n.string())
    else
      env.out.print("not a number")
    end

    let limit = ToLimit[U8](Bounded[U8])
    match limit.limit[U8, U8](6)
    | let n: U8 => env.out.print("limit " + n.string())
    else
      env.out.print("no limit")
    end

    let chain: Chain[String] = Loop[String]
    match chain.link[String, String]("c")
    | let c: Chain[String] => env.out.print("chain " + c.name())
    | None => env.out.print("no chain")
    end

    let mixed: Any val = Mixed
    match mixed
    | let s: Shown => env.out.print("shown " + s.shown())
    else
      env.out.print("not shown")
    end

    let yes: Any val = Yes
    match yes
    | let t: Tested => env.out.print("tested " + t.tested())
    else
      env.out.print("not tested")
    end
