// The lambda of a partial application in an iftype is outside of it. There, the
// type of its receiver can be a supertype whose method has no default argument:
// _J for Both, and _T for Foo. The program has other classes with such types,
// and their methods have no default argument either. No lambda has one of those
// as its receiver, so the program compiles. Cell makes the compiler look at
// types that differ only in a `^`.
trait val _I
  fun f(x: U32 = 1): U32

trait val _J
  fun f(x: U32): U32

class val Both is (_I & _J)
  new val create() => None
  fun f(x: U32 = 4): U32 => x

class val OnlyJ is _J
  new val create() => None
  fun f(x: U32): U32 => x

trait val _T
  fun f(x: U32): U32

trait val _Small

class val S is _Small
  new val create() => None

class val Foo[X: _Small val] is _T
  new val create() => None
  fun f(x: U32 = 3): U32 => x

class val Bar is _T
  new val create() => None
  fun f(x: U32): U32 => x

class Cell[A: Any #any*]
  new create() => None
  fun v(): U32 => 0

trait val _GI
  fun f[A: Any val](x: U32 = 1): U32

trait val _GJ
  fun f[A: Any val](x: U32): U32

class val GenericBoth is (_GI & _GJ)
  new val create() => None
  fun f[A: Any val](x: U32 = 5): U32 => x

class val GenericOnlyJ is _GJ
  new val create() => None
  fun f[A: Any val](x: U32): U32 => x

primitive P
  fun generic[X: _GI val](x: X): U32 =>
    iftype X <: _GJ val then (x~f[U8]())() else 0 end

  fun narrowed[X: _I val](x: X): U32 =>
    iftype X <: _J val then (x~f())() else 0 end

  fun provided[X: Any val](): U32 =>
    iftype X <: _Small val then
      let foo = Foo[X]
      (foo~f())()
    else
      0
    end

actor Main
  new create(env: Env) =>
    let j: _J = OnlyJ
    let t: _T = Bar
    env.out.print(P.narrowed[Both](Both).string() + " " + j.f(2).string())
    env.out.print(P.provided[S]().string() + " " + t.f(1).string())
    let g: _GJ = GenericOnlyJ
    env.out.print(P.generic[GenericBoth](GenericBoth).string() + " "
      + g.f[U8](6).string())
    env.out.print((Cell[String iso].v() + Cell[String iso^].v()).string())
