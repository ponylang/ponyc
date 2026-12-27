// The results of X and Y have no intersection. The result of Z includes both,
// so a call on ((X & Y) | Z) has that one.
interface val W
  fun area(width: U32, height: U32): U32

interface val H
  fun area(height: U32, width: U32): U32

interface val X
  fun f(): Array[W] val
  fun x()

interface val Y
  fun f(): Array[H] val
  fun y()

interface val Z
  fun f(): (Array[W] val | Array[H] val | None)
  fun z()

primitive Square is (W & H)
  fun area(a: U32, b: U32): U32 => a * b

class val Both
  new val create() => None
  fun f(): Array[W] val => [Square; Square]
  fun x() => None
  fun y() => None

class val Other
  let _none: Bool
  new val create(none: Bool) => _none = none
  fun f(): (Array[H] val | None) =>
    if _none then None else [Square; Square; Square] end
  fun z() => None

actor Main
  new create(env: Env) =>
    for v in [as ((X & Y) | Z): Both; Other(true); Other(false)].values() do
      env.out.print(match v.f()
        | None => "none"
        | let a: Array[W] val => "array of " + a.size().string()
        end)
    end
