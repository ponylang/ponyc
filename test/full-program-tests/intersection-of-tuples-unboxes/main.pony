// A value whose type is an intersection of tuples is a boxed tuple. Each case
// reads such a value as a tuple.
type Pair is ((U8, String) & (U8, Stringable))

primitive Make
  fun same_layout(): ((U8, String) & (U8, Stringable)) => (1, "a")

  // U8 and Any val have different representations, so the boxed tuple does
  // not have the layout of both tuple types.
  fun mixed_layout(): ((U8, String) & (Any val, Stringable)) => (2, "b")

  fun aliased(): Pair => (3, "c")

  // The box holds one of two tuple types, with different layouts.
  fun either(first: Bool)
    : ((Stringable val, Stringable val) & (Any val, Any val))
  =>
    if first then (U8(4), "d") else ("e", U8(5)) end

actor Main
  new create(env: Env) =>
    let inferred = Make.same_layout()
    (let i1, let i2) = (inferred._1, inferred._2)
    env.out.print("inferred " + i1.string() + i2)

    let typed: (U8, String) = Make.same_layout()
    env.out.print("typed " + typed._1.string() + typed._2)

    let mixed: (U8, String) = Make.mixed_layout()
    env.out.print("mixed " + mixed._1.string() + mixed._2)

    let aliased: (U8, String) = Make.aliased()
    env.out.print("alias " + aliased._1.string() + aliased._2)

    let first: (Stringable val, Stringable val) = Make.either(true)
    env.out.print("first " + first._1.string() + first._2.string())

    let second: (Stringable val, Stringable val) = Make.either(false)
    env.out.print("second " + second._1.string() + second._2.string())
