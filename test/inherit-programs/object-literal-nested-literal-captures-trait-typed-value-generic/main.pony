// An object literal provides T[U8] and overrides get with the narrower U64. T.m
// captures v = get() in a nested literal of U[Array[A] val]. m is written in T,
// where get() returns (U64 | None), so Name(v) prints "other".
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait U[B: Any val]
  fun n(): String => "u"
trait T[A: Any val]
  fun get(): (U64 | None) => None
  fun m(): U[Array[A] val] val =>
    let v = get()
    object val is U[Array[A] val] fun n(): String => Name(v) end
actor Main
  new create(env: Env) =>
    let o = object val is T[U8] fun get(): U64 => 1 end
    env.out.print(o.m().n())
