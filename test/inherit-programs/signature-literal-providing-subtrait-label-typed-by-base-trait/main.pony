// S is T0 and narrows get() to U64. M.mk returns an object literal providing S.
// label is written in T0, where get() returns (U64 | None), so label() on the
// literal prints "other".
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end
trait T0
  fun get(): (U64 | None) => None
  fun label(): String => Name(get())
trait S is T0
  fun get(): U64 => 1
trait M
  fun mk(): S val => object val is S end
class val C is M
  new val create() => None
actor Main
  new create(env: Env) =>
    env.out.print(C.mk().label())
