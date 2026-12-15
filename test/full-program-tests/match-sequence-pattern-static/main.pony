// A sequence in a pattern runs every element, and its last element is the
// value the match compares against. Here the match type is known statically.

// Only the non-last element of a sequence pattern calls this.
primitive _Side
  fun apply(env: Env) => env.out.print("side: called")

primitive Same
  fun apply[A: Equatable[A] val](env: Env, a: A, b: A): String =>
    match a
    | (env.out.print("generic: first element"); b) => "generic: matched"
    else
      "generic: no match"
    end

actor Main
  new create(env: Env) =>
    match U32(1)
    | (env.out.print("whole: first element"); U32(1)) =>
      env.out.print("whole: matched")
    else
      env.out.print("whole: no match")
    end

    match (U32(1), U32(2))
    | (U32(1); U32(99), U32(2)) =>
      env.out.print("last element: matched")
    else
      env.out.print("last element: no match")
    end

    match (U32(1), U32(2))
    | (env.out.print("element: first element"); U32(1), U32(2)) =>
      env.out.print("element: matched")
    else
      env.out.print("element: no match")
    end

    match (U32(1), U32(2))
    | (None; U32(1), U32(2)) =>
      env.out.print("other type first: matched")
    else
      env.out.print("other type first: no match")
    end

    match (U32(1), U32(2))
    | (let y: U32 = 42; env.out.print("let: " + y.string()); U32(1), U32(2)) =>
      None
    else
      env.out.print("let: no match")
    end

    match (U32(1), U32(2))
    | (let k: U32 = 5; env.out.print("guard: " + k.string()); U32(1), U32(2))
      if env.args.size() > 0
    =>
      None
    else
      env.out.print("guard: no match")
    end

    match U32(1)
    | (env.out.print("literal: first element"); 1) =>
      env.out.print("literal: matched")
    else
      env.out.print("literal: no match")
    end

    match (U32(1), U32(2))
    | (env.out.print("literals: first element"); 1, 2) =>
      env.out.print("literals: matched")
    else
      env.out.print("literals: no match")
    end

    match "x"
    | (env; "x") => env.out.print("string: matched")
    else
      env.out.print("string: no match")
    end

    match (U32(1), U32(2))
    | ((env.out.print("nested: first element"); U32(1)), U32(2)) =>
      env.out.print("nested: matched")
    else
      env.out.print("nested: no match")
    end

    // Tuple elements are checked from left to right.
    match (U32(1), U32(2))
    | (env.out.print("order: first"); U32(1),
      (env.out.print("order: second"); U32(2))) =>
      env.out.print("order: matched")
    else
      env.out.print("order: no match")
    end

    // The check stops at the first element that doesn't match, so the second
    // element's sequence doesn't run.
    match (U32(1), U32(2))
    | (U32(5), (env.out.print("stop: second element"); U32(2))) =>
      env.out.print("stop: matched")
    else
      env.out.print("stop: no match")
    end

    env.out.print(Same[String](env, "x", "x"))
    env.out.print(Same[U32](env, 1, 2))

    match U32(1)
    | (_Side(env); U32(1)) => env.out.print("side: matched")
    else
      env.out.print("side: no match")
    end
