// T.m's object literal captures v = get(). C overrides get to return U64, but m
// is written in T, where get() returns (U64 | None), so the literal's n prints
// "other".
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait U[B: Any val]
  fun n(): String => "u"
trait T
  fun get(): (U64 | None) => None
  fun m(): U[U8] val =>
    let v = get()
    object val is U[U8] fun n(): String => Name(v) end
class val C is T
  new val create() => None
  fun get(): U64 => 1
actor Main
  new create(env: Env) =>
    env.out.print(C.m().n())
