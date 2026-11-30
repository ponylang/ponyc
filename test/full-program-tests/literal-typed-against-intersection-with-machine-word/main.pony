// The literal 3 is assigned to (U8 & Stringable val), which only U8 among the
// literal types satisfies, so it is a U8. Expects "3".
actor Main
  new create(env: Env) =>
    let x: (U8 & Stringable val) = 3
    env.out.print(x.string())
