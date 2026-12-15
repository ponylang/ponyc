// A sequence in a pattern runs every element, and its last element is the
// value the match compares against. Here the match type is a union, so the
// match checks the type at runtime.

// Only the non-last element of a sequence pattern calls this.
primitive _Side
  fun apply(env: Env) => env.out.print("side: called")

actor Main
  new create(env: Env) =>
    let u: (U32 | None) = U32(1)
    match u
    | (env.out.print("union: first element"); U32(1)) =>
      env.out.print("union: matched")
    else
      env.out.print("union: no match")
    end

    let t: ((U32, U32) | String) = (U32(1), U32(2))
    match t
    | ((env.out.print("nested: first element"); U32(1)), U32(2)) =>
      env.out.print("nested: matched")
    else
      env.out.print("nested: no match")
    end

    match t
    | (env.out.print("element: first element"); U32(1), U32(2)) =>
      env.out.print("element: matched")
    else
      env.out.print("element: no match")
    end

    match t
    | (U32(1); U32(99), U32(2)) =>
      env.out.print("last element: matched")
    else
      env.out.print("last element: no match")
    end

    match t
    | (let y: U32 = 7; env.out.print("let: " + y.string()); U32(1), U32(2)) =>
      None
    else
      env.out.print("let: no match")
    end

    // The first element has type `Any val`, so the match checks its type at
    // runtime.
    let a: Any val = U32(1)
    let b: ((Any val, U32) | None) = (a, U32(2))
    match b
    | (env.out.print("boxed: first element"); U32(1), U32(2)) =>
      env.out.print("boxed: matched")
    else
      env.out.print("boxed: no match")
    end

    match b
    | (let z: USize = env.args.size() + 40
      env.out.print("boxed let: " + z.string()); U32(1), U32(2)) =>
      None
    else
      env.out.print("boxed let: no match")
    end

    // The subject's type doesn't match the sequence's type, so the sequence
    // doesn't run.
    let n: (U32 | None) = None
    match n
    | (env.out.print("other type: first element"); U32(1)) =>
      env.out.print("other type: matched")
    else
      env.out.print("other type: no match")
    end

    // Tuple elements are checked from left to right.
    match t
    | (env.out.print("order: first"); U32(1),
      (env.out.print("order: second"); U32(2))) =>
      env.out.print("order: matched")
    else
      env.out.print("order: no match")
    end

    // The check stops at the first element that doesn't match, so the second
    // element's sequence doesn't run.
    match t
    | (U32(5), (env.out.print("stop: second element"); U32(2))) =>
      env.out.print("stop: matched")
    else
      env.out.print("stop: no match")
    end

    match t
    | (_Side(env); U32(1), U32(2)) => env.out.print("side: matched")
    else
      env.out.print("side: no match")
    end

    // A sequence ending in `None` covers `None`.
    match \exhaustive\ n
    | let x: U32 => env.out.print("none: U32")
    | (env.out.print("none: first element"); None) =>
      env.out.print("none: matched")
    end
