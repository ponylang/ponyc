// A call that omits an argument runs the default argument of the specialization
// that the type arguments select, also when only the type arguments of the code
// around the call decide which one that is. The default can use what the guard
// says about the type parameter.

trait val _Bar
trait val _Qux

class _NeedBar[T: _Bar val]
  new create() => None
  fun size(): USize => 1

class _C[A: Any val]
  new create() => None
  fun f(x: USize = _NeedBar[A].size() + 10): USize iftype A <: _Bar => x
  fun f(x: USize = 0): USize => 100 + x

primitive _P
  fun f[A: Any val](a: A,
    y: USize = iftype A <: _Qux then _NeedBar[A].size() + 1 else 3 end): USize
    iftype A <: _Bar
  =>
    y
  fun f[A: Any val](a: A, y: USize = 0): USize => 100 + y

// The guard is on the class's own type parameter, and the call on `this`.
class _Own[A: Any val]
  new create() => None
  fun call(): USize => f()
  fun f(x: USize = 7): USize iftype A <: _Bar => x
  fun f(x: USize = 0): USize => 100 + x

trait _HasF
  fun f(x: USize = 1000): USize
class _Inherits[A: Any val] is _HasF
  new create() => None
  fun f(x: USize = 8): USize iftype A <: _Bar => x
  fun f(x: USize = 0): USize => 100 + x

primitive _G[A: Any val]
  fun of_type(): USize => _C[A].f()
  fun of_method(a: A): USize => _P.f[A](a)

primitive _B is _Bar
primitive _BQ is (_Bar & _Qux)

actor Main
  new create(env: Env) =>
    env.out.print(_C[_B].f().string() + " " + _G[_B].of_type().string())
    env.out.print(_C[U8].f().string() + " " + _G[U8].of_type().string())
    env.out.print(_P.f[_B](_B).string() + " " + _G[_B].of_method(_B).string())
    env.out.print(_P.f[_BQ](_BQ).string() + " "
      + _G[_BQ].of_method(_BQ).string())
    env.out.print(_P.f[U8](0).string() + " " + _G[U8].of_method(0).string())
    env.out.print(_Own[_B].call().string() + " " + _Own[U8].call().string())
    let b: _HasF = _Inherits[_B]
    let u: _HasF = _Inherits[U8]
    env.out.print(b.f().string() + " " + u.f().string())
