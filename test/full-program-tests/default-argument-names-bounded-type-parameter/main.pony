// A trait takes one method from two traits. The default argument has the same
// text in both and names the method's type parameter. The capability of that
// type parameter can differ between the traits, because of the constraint on
// `A` or because of a guard. One class takes the methods from the trait that
// has their bodies. Another provides the trait that takes both, and writes the
// methods again.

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

trait Both is (Source[String val] & Sink[String val] & OtherSink[String val])

class FromSource is Source[String val]
  new create() => None

class Bounded is Both
  new create() => None

  fun bound[D: String val](
    f: Show[D] = {(y: D): String => "default"} val,
    y: D)
    : String
  =>
    "Bounded " + f(consume y)

  fun plain[D: String val](y: (Array[D] | None) = None): String =>
    match y
    | None => "none in Bounded"
    | let ys: Array[D] => "array in Bounded of " + ys.size().string()
    end

  fun specialized[D: String val](f: Any val = {(y: D) => None} val): String =>
    "Bounded"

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

trait BothNarrowed is (Guarded[Any val] & Unguarded)

class FromGuarded is Guarded[Any val]
  new create() => None

class Narrowed is BothNarrowed
  new create() => None

  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String =>
    "Narrowed any"

  fun each[D: Any #any](f: Any val = {(y: D) => None} val): String
    iftype D <: Any val
  =>
    "Narrowed val"

  fun always[D: Any val](y: D,
    f: Show[D] = {(y: D): String => iftype D <: U8 then "U8" else "other" end}
      val): String
  =>
    "Narrowed " + f(y)

actor Main
  new create(env: Env) =>
    let b = FromSource
    let sink: Sink[String val] = Bounded
    env.out.print(b.bound[String val](where y = "y"))
    env.out.print(sink.bound[String val](where y = "y"))
    env.out.print(b.plain[String val]() + ", " +
      sink.plain[String val](["y"]))
    env.out.print(b.specialized[String val]())

    let n = FromGuarded
    let unguarded: Unguarded = Narrowed
    env.out.print(n.each[String val]() + " " + n.each[String ref]())
    env.out.print(unguarded.each[String val]() + " " +
      unguarded.each[String ref]())
    env.out.print(n.always[U8](1) + " " + n.always[String]("y"))
    env.out.print(unguarded.always[U8](1) + " " +
      unguarded.always[String]("y"))
