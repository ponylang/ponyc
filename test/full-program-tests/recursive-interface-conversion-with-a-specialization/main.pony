// Each object gets the methods of the interface only if the `iftype` guard on
// its method holds. That check of Impl against Next takes more steps for real
// types than for type parameters. If the compiler gives the object the
// interface's methods and then calls the default method, None is read as a
// Data.

interface val Next[Q: Any val, R: Any val]
  fun first[X: Any val](): Next[X, R]
  fun swap(): Next[R, Q]
  fun name(): String

class val Impl[Q: Any val, R: Any val]
  new val create() => None
  fun first[X: Any val](): Impl[X, R] => Impl[X, R]
  fun swap(): Impl[R, Q] => Impl[R, Q]
  fun name(): String => "impl"

class val Data
  let s: String = "data"

interface val HasPick
  fun pick(): Data

class val OnType[T: Any val, N: Any val]
  new val create() => None
  fun pick(): (Data | None) => None
  fun pick(): Data iftype T <: N => Data

interface val HasGenericPick[T: Any val]
  fun pick[S: T](t: S): Data

class val OnMethod[N: Any val]
  new val create() => None
  fun pick[T: Any val](t: T): (Data | None) => None
  fun pick[T: Any val](t: T): Data iftype T <: N => Data

primitive Fits[T: Any val, N: Any val]
  fun apply(): String =>
    iftype T <: N then "fits" else "doesn't fit" end

primitive Show[A: Any val, B: Any val]
  fun on_type(): String =>
    let h: HasPick = OnType[Impl[A, B], Next[A, B]]
    h.pick().s

  fun in_a_body(): String =>
    Fits[Impl[A, B], Next[A, B]]()

  fun on_method(): String =>
    let p: HasGenericPick[Impl[A, B]] = OnMethod[Next[A, B]]
    p.pick[Impl[A, B]](Impl[A, B]).s

actor Main
  new create(env: Env) =>
    env.out.print("on type: " + Show[U8, String].on_type())
    env.out.print("on method: " + Show[U8, String].on_method())

    env.out.print("in a body: " + Show[U8, String].in_a_body())

    let a: Any val = OnType[Impl[U8, String], Next[U8, String]]
    match a
    | let h: HasPick => env.out.print("match: " + h.pick().s)
    else
      env.out.print("no match")
    end
