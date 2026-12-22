// A default argument inherited from a trait holds an iftype on a type
// parameter of the method, and its then branch uses the narrowed type: as a
// type argument where only a Bar fits, or as the receiver of a constructor
// call. A call whose type argument doesn't satisfy the condition must take
// the else branch, whether the call is written with the type argument, made
// from generic code, or made to a guarded specialization. Expects 10 and 30
// for a Bar type argument and then a U8 from a direct call, a generic caller,
// and the guarded specialization provided by FromGuarded and by
// GenericGuarded[U8]; then 255 and 7 for a U8 and a U16 from the
// constructor call.
trait val Bar

primitive B is Bar

class NeedBar[A: Bar val]
  new create() => None
  fun v(): U8 => 10

trait T
  fun f[X: Any val](x: X,
    y: U8 = iftype X <: Bar then NeedBar[X].v() else 30 end): U8
  =>
    y

interface val HasMax
  new val max_value()

trait Value
  fun f[X: HasMax](x: X,
    y: U64 = iftype X <: U8 then X.max_value().u64() else 7 end): U64
  =>
    y

trait Guarded[A: Any val]
  fun f[X: Any val](x: X, y: U8 = 0): U8 => y
  fun f[X: Any val](x: X,
    y: U8 = iftype X <: Bar then NeedBar[X].v() else 30 end): U8
    iftype A <: U8
  =>
    y

primitive FromT is T
primitive FromValue is Value
primitive FromGuarded is Guarded[U8]
class GenericGuarded[Q: Any val] is Guarded[Q]
  new create() => None

primitive Generic
  fun call[Z: Any val](z: Z): U8 => FromT.f[Z](z)

actor Main
  new create(env: Env) =>
    env.out.print(FromT.f[B](B).string() + " " + FromT.f[U8](7).string())
    env.out.print(Generic.call[B](B).string() + " " +
      Generic.call[U8](7).string())
    env.out.print(FromGuarded.f[B](B).string() + " " +
      FromGuarded.f[U8](7).string())
    env.out.print(GenericGuarded[U8].f[B](B).string() + " " +
      GenericGuarded[U8].f[U8](7).string())
    env.out.print(FromValue.f[U8](1).string() + " " +
      FromValue.f[U16](1).string())
