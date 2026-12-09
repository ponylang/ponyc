// A guarded method's default arguments are used only where its guard holds,
// so an iftype, an object literal or a lambda in a default can use the guard's
// narrowing, as a plain default such as `NeedBar[A].size()` can. Main comes
// first, so ponyc checks each default for a call in Main before it checks
// the method that declares the default. Expects:
// - 1 3 100 from an iftype in a default, for a Bar, a Bar & Qux and a U8;
// - 1 100 from an object literal and 1 100 from a lambda, for a Bar and a U8;
// - 1 3 100 and 1 100 from the iftype and lambda forms inherited from traits;
// - 2 14 100 from an `and` guard, for a Bar & Qux, a Bar & Qux & Baz and a
//   Bar;
// - 6 10 10 100 from an `or` guard's lambda and iftype defaults, for a Bar &
//   Qux, a Qux, a Baz and a U8;
// - 2 1 100 from an iftype inside a lambda in a default, for a Bar & Qux, a
//   Bar and a U8;
// - 13 1 100 from a lambda and an object literal inside an iftype in a
//   default, for a Bar & Qux, a Bar and a U8;
// - 43 46 100 from a constructor's iftype and lambda defaults, for a Bar &
//   Qux, a Bar and a U8;
// - be 3 from a behaviour's lambda and iftype defaults, for a Bar & Qux.
actor Main
  new create(env: Env) =>
    env.out.print(Iftype[B].f().string() + " " + Iftype[BQ].f().string() +
      " " + Iftype[U8].f().string())
    env.out.print(Literal[B].f().string() + " " + Literal[U8].f().string())
    env.out.print(Lambda[B].f().string() + " " + Lambda[U8].f().string())
    env.out.print(FromInherited[B].f().string() + " " +
      FromInherited[BQ].f().string() + " " + FromInherited[U8].f().string())
    env.out.print(FromInheritedLambda[B].f().string() + " " +
      FromInheritedLambda[U8].f().string())
    env.out.print(And[BQ].f().string() + " " + And[BQZ].f().string() + " " +
      And[B].f().string())
    env.out.print(Or[BQ].f().string() + " " + Or[Q].f().string() + " " +
      Or[Z].f().string() + " " + Or[U8].f().string())
    env.out.print(IftypeInLambda[BQ].f().string() + " " +
      IftypeInLambda[B].f().string() + " " + IftypeInLambda[U8].f().string())
    env.out.print(LitInIftype[BQ].f().string() + " " +
      LitInIftype[B].f().string() + " " + LitInIftype[U8].f().string())
    env.out.print(Ctor[BQ].v.string() + " " + Ctor[B].v.string() + " " +
      Ctor[U8].v.string())
    Act[BQ](env).b()

trait val Bar
trait val Qux
trait val Baz

interface val Sz
  fun apply(): USize

class NeedBar[T: Bar val]
  new create() => None
  fun size(): USize => 1

class NeedBarQux[T: (Bar val & Qux val)]
  new create() => None
  fun size(): USize => 2

class NeedQuxOrBaz[T: (Qux val | Baz val)]
  new create() => None
  fun size(): USize => 3

class Iftype[A: Any val]
  new create() => None
  fun f(x: USize = NeedBar[A].size(),
    y: USize = iftype A <: Qux then NeedBar[A].size() + 1 else 0 end): USize
    iftype A <: Bar
  =>
    x + y
  fun f(x: USize = 0, y: USize = 0): USize => 100

class Literal[A: Any val]
  new create() => None
  fun f(x: Sz = object val is Sz fun apply(): USize => NeedBar[A].size() end)
    : USize
    iftype A <: Bar
  =>
    x()
  fun f(x: Sz = object val is Sz fun apply(): USize => 0 end): USize => 100

class Lambda[A: Any val]
  new create() => None
  fun f(x: {(): USize} val = {(): USize => NeedBar[A].size()}): USize
    iftype A <: Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

trait Inherited[A: Any val]
  fun f(x: USize = NeedBar[A].size(),
    y: USize = iftype A <: Qux then NeedBar[A].size() + 1 else 0 end): USize
    iftype A <: Bar
  =>
    x + y
  fun f(x: USize = 0, y: USize = 0): USize => 100

class FromInherited[A: Any val] is Inherited[A]
  new create() => None

trait InheritedLambda[A: Any val]
  fun f(x: {(): USize} val = {(): USize => NeedBar[A].size()}): USize
    iftype A <: Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

class FromInheritedLambda[A: Any val] is InheritedLambda[A]
  new create() => None

class And[A: Any val]
  new create() => None
  fun f(x: {(): USize} val = {(): USize => NeedBarQux[A].size()},
    y: USize = iftype A <: Baz then NeedBarQux[A].size() + 10 else 0 end)
    : USize
    iftype A <: Bar and A <: Qux
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class Or[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val = {(): USize => NeedQuxOrBaz[A].size()},
    y: USize = iftype A <: Bar then NeedQuxOrBaz[A].size() else 7 end)
    : USize
    iftype A <: Qux or A <: Baz
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class LitInIftype[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val =
      iftype A <: Qux then
        {(): USize => NeedBar[A].size() + 1}
      else
        {(): USize => NeedBar[A].size()}
      end,
    y: USize =
      iftype A <: Qux then
        (object val fun apply(): USize => NeedBar[A].size() + 10 end)()
      else
        0
      end)
    : USize
    iftype A <: Bar
  =>
    x() + y
  fun f(x: {(): USize} val = {(): USize => 0}, y: USize = 0): USize => 100

class IftypeInLambda[A: Any val]
  new create() => None
  fun f(
    x: {(): USize} val =
      {(): USize =>
        iftype A <: Qux then NeedBar[A].size() + 1 else NeedBar[A].size() end
      })
    : USize
    iftype A <: Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100

class Ctor[A: Any val]
  let v: USize
  new create(
    x: USize = iftype A <: Qux then NeedBar[A].size() + 1 else 5 end,
    y: {(): USize} val = {(): USize => NeedBar[A].size() + 40})
    iftype A <: Bar
  =>
    v = x + y()
  new create(x: USize = 0, y: {(): USize} val = {(): USize => 0}) =>
    v = 100

actor Act[A: Any val]
  let _env: Env
  new create(env: Env) => _env = env
  be b(
    x: {(): USize} val = {(): USize => NeedBar[A].size()},
    y: USize = iftype A <: Qux then NeedBar[A].size() + 1 else 0 end)
    iftype A <: Bar
  =>
    _env.out.print("be " + (x() + y).string())
  be b(x: {(): USize} val = {(): USize => 0}, y: USize = 0) =>
    _env.out.print("be plain")

primitive B is Bar
primitive BQ is (Bar & Qux)
primitive BQZ is (Bar & Qux & Baz)
primitive Q is Qux
primitive Z is Baz
