// A value whose type is a union or an intersection of tuples is a boxed tuple.
// Each case sends such a value to a behaviour that takes a tuple.
primitive Make
  fun union(first: Bool): ((U8, String val) | (U8, Array[U8] val)) =>
    if first then (1, "a") else (2, recover val Array[U8] end) end

  fun isect(): ((U8, String val) & (U8, Stringable val)) => (3, "c")

actor Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be from_union(t: (U8, Any val)) =>
    _out.print("union " + t._1.string())

  be from_isect(t: (U8, String val)) =>
    _out.print("intersection " + t._1.string() + t._2)

actor Main
  new create(env: Env) =>
    let r = Receiver(env.out)
    r.from_union(Make.union(true))
    r.from_union(Make.union(false))
    r.from_isect(Make.isect())
