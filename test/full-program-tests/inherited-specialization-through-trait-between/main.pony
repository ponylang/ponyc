// A type takes a method with an iftype guard through a trait in between, and
// that trait passes type arguments on. After `ponyc` simplifies the guard, it
// isn't the same in each type that inherits it. The body, the signature and the
// default argument must still be those of the trait that has them, for the type
// arguments that it gets.

primitive _IsU8
  fun apply[Z: Any val](): U32 => iftype Z <: U8 then 1 else 2 end

// _BodyN has _Body under two sets of type arguments. Only the one with U8 has a
// body for the guard.
trait val _Body[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](): U32 => 0
  fun f[X: P, Y: X](): U32 iftype Z <: String and X <: P and Q <: X
  fun f[X: P, Y: X](): U32 iftype Z <: U8 and X <: P and Q <: X =>
    _IsU8[Z]()

trait val _BodyN[P: Any #any] is (_Body[P, P, String] & _Body[P, P, U8])
  fun f[X: P, Y: X](): U32 => 3

primitive _BodyC is _BodyN[String]

trait val _Call[P: Any val]
  fun f[X: P](n: U32): U32 => 0
  fun f[X: P](n: U32): U32 iftype P <: U8 and X <: U8 => n + 1

trait val _CallN[P: Any val] is _Call[P]

primitive _CallC is _CallN[U8]

trait val _Default[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](n: U32 = _IsU8[Z]()): U32 => 0
  fun f[X: P, Y: X](n: U32 = _IsU8[Z]()): U32 iftype X <: P and Q <: X => n

trait val _DefaultN[P: Any #any, Z: Any val] is _Default[P, P, Z]

primitive _DefaultU8 is _DefaultN[String, U8]
primitive _DefaultU16 is _DefaultN[String, U16]

// Both traits have a body for each guard, so _TwoBodiesD has none and
// _TwoBodiesC writes its own. A call through _TwoBodiesD must still find a
// default argument.
class _C
  new create() => None

trait _TwoBodiesA[P, Q]
  fun f(x: Any val = U32(5)): U32 => 0
  fun f(x: Any val = U32(5)): U32 iftype Q <: P => 1
  fun f(x: Any val = U32(5)): U32 iftype P <: Q => 2

trait _TwoBodiesB[P, Q]
  fun f(x: Any val = U32(5)): U32
  fun f(x: Any val = U32(5)): U32 iftype Q <: P => 11
  fun f(x: Any val = U32(5)): U32 iftype P <: Q => 12

trait _TwoBodies[P, Q] is (_TwoBodiesA[P, Q] & _TwoBodiesB[P, Q])

trait _TwoBodiesD[Z: _C #read, Y: Z] is _TwoBodies[Y, Z]

class _TwoBodiesC is _TwoBodiesD[_C ref, _C ref]
  new create() => None
  fun f(x: Any val = U32(5)): U32 =>
    match x
    | let n: U32 => n
    else
      0
    end

primitive _CallTwoBodies
  fun default_argument[Z: _C #read, Y: Z](d: _TwoBodiesD[Z, Y]): U32 => d.f()
  fun argument[Z: _C #read, Y: Z](d: _TwoBodiesD[Z, Y]): U32 => d.f(None)

actor Main
  new create(env: Env) =>
    let call: _CallN[U8] = _CallC
    env.out.print("body " + _BodyC.f[String, String]().string())
    env.out.print("call " + call.f[U8](3).string())
    env.out.print("default U8 " + _DefaultU8.f[String, String]().string())
    env.out.print("default U16 " + _DefaultU16.f[String, String]().string())
    env.out.print("two bodies default " +
      _CallTwoBodies.default_argument[_C ref, _C ref](_TwoBodiesC).string())
    env.out.print("two bodies " +
      _CallTwoBodies.argument[_C ref, _C ref](_TwoBodiesC).string())
