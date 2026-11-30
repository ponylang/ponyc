// O overrides get to return U64 and inherits label, which passes get() to Name
// and also matches on it. label is written in T, where get() returns
// (U64 | None), so Name prints "other", and the match finds O's U64, 7.
// Expects "other u64 7".
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T
  fun get(): (U64 | None) => None
  fun label(): String =>
    let v =
      match get()
      | let n: U64 => "u64 " + n.string()
      | None => "none"
      end
    Name(get()) + " " + v
class val O is T
  new val create() => None
  fun get(): U64 => 7
actor Main
  new create(env: Env) =>
    env.out.print(O.label())
