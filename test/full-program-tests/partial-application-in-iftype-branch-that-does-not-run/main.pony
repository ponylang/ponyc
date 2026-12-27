// The partial application is in a branch that A excludes, and the call that
// omits the argument is after it. A's constructor and method have no default
// argument for the call. The lambda never exists for A, so nothing makes that
// call. The same goes for A2, which has a default argument for only one of the
// parameters.
interface val _Needs
  new val create(x: U32)
  fun f(x: U32): U32
  fun v(): U32

interface val _Omits
  new val create(x: (U32 | None) = 1)
  fun f(x: (U32 | None) = 1): U32
  fun v(): U32

class val A is _Needs
  let _n: U32
  new val create(x: U32) => _n = x
  fun f(x: U32): U32 => x
  fun v(): U32 => _n

class val B is _Omits
  let _n: U32
  new val create(x: (U32 | None) = 4) =>
    _n = match x | let n: U32 => n else 0 end
  fun f(x: (U32 | None) = 5): U32 => match x | let n: U32 => n else 0 end
  fun v(): U32 => _n

primitive _Plain[X: _Needs]
  fun apply(x: U32 = 7): X => X(x)

primitive _PlainF
  fun apply(x: U32 = 8): U32 => x

interface val _Needs2
  new val create(x: U32 = 1, y: U32)
  fun v(): U32

interface val _Omits2
  new val create(x: U32 = 1, y: (U32 | None) = 1)
  fun v(): U32

class val A2 is _Needs2
  let _n: U32
  new val create(x: U32 = 2, y: U32) => _n = x + y
  fun v(): U32 => _n

class val B2 is _Omits2
  let _n: U32
  new val create(x: U32 = 3, y: (U32 | None) = 4) =>
    _n = x + match y | let n: U32 => n else 0 end
  fun v(): U32 => _n

interface _Make[X: _Needs]
  fun box apply(x: U32 = 0): X

primitive P
  fun make[X: _Needs](): U32 =>
    let l = iftype X <: _Omits then X~create() else _Plain[X] end
    l().v()

  fun make_or_return[X: _Needs](): U32 =>
    let l = iftype X <: _Omits then X~create() else return 9 end
    l().v()

  fun method[X: _Needs](x: X): U32 =>
    let l = iftype X <: _Omits then x~f() else _PlainF end
    l()

  fun second[X: _Needs2](): U32 =>
    let l = iftype X <: _Omits2 then X~create() else return 9 end
    l().v()

  fun through_interface[X: _Needs](): U32 =>
    let l = iftype X <: _Omits then X~create() else return 9 end
    _call[X](l)

  fun _call[X: _Needs](m: _Make[X] box): U32 => m().v()

  fun nested[X: _Needs](): U32 =>
    let l = iftype X <: _Omits then X~create() else return 9 end
    let n = l~apply()
    n().v()

actor Main
  new create(env: Env) =>
    env.out.print(P.make[A]().string() + " " + P.make[B]().string())
    env.out.print(P.make_or_return[A]().string() + " "
      + P.make_or_return[B]().string())
    env.out.print(P.method[A](A(1)).string() + " "
      + P.method[B](B(1)).string())
    env.out.print(P.second[A2]().string() + " " + P.second[B2]().string())
    env.out.print(P.through_interface[A]().string() + " "
      + P.through_interface[B]().string())
    env.out.print(P.nested[A]().string() + " " + P.nested[B]().string())
