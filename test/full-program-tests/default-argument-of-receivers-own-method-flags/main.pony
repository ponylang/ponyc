// A default argument that a class inherits runs with the class's type. An error
// that it handles still runs the `dispose` of its `with` block and the `then`
// of its `try`, also when the call is on a type parameter or a trait, or goes
// through a partial application.
use @printf[I32](fmt: Pointer[U8] tag, ...)

class _Disposed
  new create() => None
  fun dispose() => @printf("disposed ".cstring())

primitive _Fail
  fun apply(): U8 ? => error

primitive _Then
  fun apply() => @printf("then ".cstring())

trait _T
  fun f(x: U8 = try with d = _Disposed do _Fail()? end else 1 end): U8 => x
  fun g(x: U8 = try try _Fail()? else _Fail()? then _Then() end else 2 end)
    : U8
  => x

class _C is _T
  new create() => None

interface _Apply
  fun apply(x: U8 = 0): U8

primitive _P
  fun f(x: U8 = try with d = _Disposed do _Fail()? end else 3 end): U8 => x

primitive _Call[A: _T #read]
  fun f(x: A): U8 => x.f()
  fun g(x: A): U8 => x.g()

actor Main
  new create(env: Env) =>
    @printf("%d\n".cstring(), _Call[_C].f(_C))
    @printf("%d\n".cstring(), _Call[_C].g(_C))
    let t: _T = _C
    @printf("%d\n".cstring(), t.f())
    @printf("%d\n".cstring(), t.g())
    let p: _Apply = _P~f()
    @printf("%d\n".cstring(), p())
