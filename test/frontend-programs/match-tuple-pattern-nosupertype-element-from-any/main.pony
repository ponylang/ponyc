// A \nosupertype\ type can't come out of `Any`, so neither can a tuple that
// holds one.
class \nosupertype\ N

actor Main
  new create(env: Env) =>
    let a: Any val = U32(1)
    match a
    | (let n: N val, let m: U32) => None
    end
    match a
    | (let x: U32, (let n: N val, let m: U32)) => None
    end
