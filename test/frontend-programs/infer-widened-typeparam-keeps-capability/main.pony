use @pony_exitcode[None](code: I32)

// Inference widens a type parameter reference's capability to fit a
// concrete constraint: h(b) infers A = B tag and hb(b) infers A = B box.
// Instantiating g and gr with String ref has to keep the widened capability,
// or h and hb would run with A = String ref, outside their constraints.

primitive Q
  fun h[A: String tag](a: A): Bool =>
    iftype A <: String ref then false else true end

  fun g[B: String #alias](b: B): Bool => h(b)

  fun hb[A: String box](a: A): Bool =>
    iftype A <: String ref then false else true end

  fun gr[B: String ref](b: B): Bool => hb(b)

actor Main
  new create(env: Env) =>
    let s: String ref = String
    let ok = Q.g[String ref](s) and Q.gr[String ref](s)
    @pony_exitcode(if ok then 0 else 1 end)
