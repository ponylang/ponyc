// The object literal provides T as T[U8] through S1 and as T[String] through
// S2, and takes T's label() under both without defining it. Expects the error.
trait T[A: Any val]
  fun label(): String => "t"

trait S1 is T[U8]
trait S2 is T[String]

actor Main
  new create(env: Env) =>
    let o = object is (S1 & S2) end
    env.out.print(o.label())
