actor Main
  new create(env: Env) =>
    let captured_count: U32 = 1
    let a = object
      // `captured_count` is a later field, so this is the outer variable,
      // and the literal captures it under a generated name.
      let first: U32 = captured_count + 1
      let captured_count: U32 = 3
      be go() => None
    end
    a.go()
