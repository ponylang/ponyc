// Inside a recover expression, a tuple parameter that isn't sendable has `tag`
// elements when it is used as a whole. It can be used as an interface there.

actor Main
  new create(env: Env) =>
    env.out.print(_pair(([1], 2)))
    env.out.print(_nested((([3], true), 4)))
    env.out.print(_only(([5], 6)))

  fun _pair(x: (Array[U8] ref, U8)): String =>
    recover val
      let a: Any tag = x
      String .> append((a is x).string() + " " + x._2.string())
    end

  fun _nested(x: ((Array[U8] ref, Bool), U8)): String =>
    recover val
      let a: Any tag = x
      let b: Any tag = x._1
      String
        .> append((a is x).string() + " " + (b is x._1).string())
        .> append(" " + x._1._2.string() + " " + x._2.string())
    end

  // Nothing else in the program has the type of this reference.
  fun _only(x: (Array[U8] ref, U16)): String =>
    recover val
      let a: Any tag = x
      String .> append(if a is None then "none" else "tuple" end)
    end
