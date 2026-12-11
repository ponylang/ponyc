// A bare lambda isn't a subtype of `Any`, so neither is a tuple that holds
// one.
actor Main
  new create(env: Env) =>
    let f = @{(x: U32): U32 => x}
    let a: Any val = (f, U32(1))
