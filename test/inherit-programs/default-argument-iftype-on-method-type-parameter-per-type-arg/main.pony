// An inherited default argument holds an iftype on a type parameter of the
// method, not of the trait. Each call must take the branch that its type
// argument selects, as it does for a method written in the type itself.
// Expects 10 for a Bar type argument and 30 for a U8 from: a primitive's own
// method, a trait, an interface, a trait reached through another trait, a call
// through the trait type (which uses the trait's own default), a generic
// class, a partial application, and a tuple subject with (Bar, Bar) then
// (Bar, U8). Nested iftypes with an elseif expect 11 10 20 30 for a Bar & Qux,
// a Bar, a U8 and a String. A later parameter's default that tests a generic
// trait's type parameter together with the method's expects 1 3 for a Bar
// trait argument and 3 3 for a U8.
trait val Bar
trait val Qux

primitive B is Bar
primitive BQ is (Bar & Qux)

primitive Own
  fun f[X: Any val](x: X, y: U8 = iftype X <: Bar then 10 else 30 end): U8 =>
    y

trait T
  fun f[X: Any val](x: X, y: U8 = iftype X <: Bar then 10 else 30 end): U8 =>
    y

interface I
  fun f[X: Any val](x: X, y: U8 = iftype X <: Bar then 10 else 30 end): U8 =>
    y

trait T2 is T

trait Tuple
  fun f[X: Any val, Y: Any val](x: X, w: Y,
    y: U8 = iftype (X, Y) <: (Bar, Bar) then 10 else 30 end): U8
  =>
    y

trait Nested
  fun f[X: Any val](x: X,
    y: U8 =
      iftype X <: Bar then
        iftype X <: Qux then 11 else 10 end
      elseif X <: U8 then
        20
      else
        30
      end)
    : U8
  =>
    y

trait Mixed[A: Any val]
  fun f[X: Any val](x: X, z: U8 = 0,
    y: U8 = iftype (A, X) <: (Bar, Bar) then 1 else 3 end): U8
  =>
    y

primitive FromT is T
primitive FromI is I
primitive FromT2 is T2
class G[Q: Any val] is T
  new create() => None
primitive FromTuple is Tuple
primitive FromNested is Nested
class FromMixed[Q: Any val] is Mixed[Q]
  new create() => None

actor Main
  new create(env: Env) =>
    let t: T val = FromT2
    env.out.print(Own.f[B](B).string() + " " + Own.f[U8](1).string())
    env.out.print(FromT.f[B](B).string() + " " + FromT.f[U8](1).string())
    env.out.print(FromI.f[B](B).string() + " " + FromI.f[U8](1).string())
    env.out.print(FromT2.f[B](B).string() + " " + FromT2.f[U8](1).string())
    env.out.print(t.f[B](B).string() + " " + t.f[U8](1).string())
    env.out.print(G[U8].f[B](B).string() + " " + G[U8].f[U8](1).string())
    let pb = FromT~f[B](B)
    let pu = FromT~f[U8](1)
    env.out.print(pb().string() + " " + pu().string())
    env.out.print(FromTuple.f[B, B](B, B).string() + " " +
      FromTuple.f[B, U8](B, 1).string())
    env.out.print(FromNested.f[BQ](BQ).string() + " " +
      FromNested.f[B](B).string() + " " + FromNested.f[U8](1).string() + " " +
      FromNested.f[String]("s").string())
    env.out.print(FromMixed[B].f[B](B).string() + " " +
      FromMixed[B].f[U8](1).string())
    env.out.print(FromMixed[U8].f[B](B).string() + " " +
      FromMixed[U8].f[U8](1).string())
