// T.m captures v = get(), and C overrides get to return U64. m is written in T,
// where get() returns (U64 | None), so Name[(U64 | None)](v) and Name(v) both
// print "other": "other/other". The literal provides T[Array[A] val].
primitive Name
  fun apply[X](x: X): String =>
    iftype X <: U64 then "u64" else "other" end

trait T[A: Any val]
  fun get(): (U64 | None) => None
  fun label(): String => "leaf"
  fun m(): T[Array[A] val] val =>
    let v = get()
    object val is T[Array[A] val]
      fun label(): String => Name[(U64 | None)](v) + "/" + Name(v)
    end

class val C is T[U8]
  new val create() => None
  fun get(): U64 => 1

actor Main
  new create(env: Env) =>
    env.out.print(C.m().label())
