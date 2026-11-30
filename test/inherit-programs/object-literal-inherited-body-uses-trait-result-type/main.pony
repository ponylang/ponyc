// An object literal provides T and overrides get with the narrower U64. label
// is written in T, where get() returns (U64 | None), so Name prints "other", as
// it does for a named class, and the match finds the literal's U64, 7.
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
actor Main
  new create(env: Env) =>
    let o = object val is T fun get(): U64 => 7 end
    env.out.print(o.label())
