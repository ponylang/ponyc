// A class takes one method from two traits. The default argument has the same
// text in both and names the method's type parameter. The capability of that
// type parameter can differ between the traits, because of the constraint on
// `A` or because of a guard.

interface val Show[D: Any #any]
  fun apply(y: D): String

trait Source[A: Any #any]
  fun bound[D: A](f: Show[D] = {(y: D): String => "default"} val, y: D): String
  =>
    "Source " + f(consume y)

  fun plain[D: A](y: (Array[D] | None) = None): String =>
    match y
    | None => "none"
    | let ys: Array[D] => "array of " + ys.size().string()
    end

  fun specialized[D: A](f: Any val = {(y: D) => None} val): String => "any"
  fun specialized[D: A](f: Any val = {(y: D) => None} val): String
    iftype A <: Any val
  =>
    "val"

trait Sink[A: Any val]
  fun bound[D: A](f: Show[D] = {(y: D): String => "default"} val, y: D): String
  fun plain[D: A](y: (Array[D] | None) = None): String

trait OtherSink[A: Any #any]
  fun specialized[D: A](f: Any val = {(y: D) => None} val): String

class Bounded is (Source[String val] & Sink[String val] & OtherSink[String val])
  new create() => None

trait Guarded[B: Any #any]
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String => "any"
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: B
  =>
    "B"

  fun always[D: Any val](y: D,
    f: Show[D] = {(y: D): String => iftype D <: U8 then "U8" else "other" end}
      val): String
  =>
    "unguarded"

  fun always[D: Any val](y: D,
    f: Show[D] = {(y: D): String => iftype D <: U8 then "U8" else "other" end}
      val): String iftype D <: B
  =>
    f(y)

trait Unguarded
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: Any val

  fun always[D: Any val](y: D,
    f: Show[D] = {(y: D): String => iftype D <: U8 then "U8" else "other" end}
      val): String

class Narrowed is (Guarded[Any val] & Unguarded)
  new create() => None

actor Main
  new create(env: Env) =>
    let b = Bounded
    let sink: Sink[String val] = b
    env.out.print(b.bound[String val](where y = "y"))
    env.out.print(sink.bound[String val](where y = "y"))
    env.out.print(b.plain[String val]() + ", " +
      sink.plain[String val](["y"]))
    env.out.print(b.specialized[String val]())

    let n = Narrowed
    let unguarded: Unguarded = n
    env.out.print(n.each[String val]() + " " + n.each[String ref]())
    env.out.print(unguarded.each[String val]() + " " +
      unguarded.each[String ref]())
    env.out.print(n.always[U8](1) + " " + n.always[String]("y"))
    env.out.print(unguarded.always[U8](1) + " " +
      unguarded.always[String]("y"))
