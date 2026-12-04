// A tuple with a \nosupertype\ element isn't a subtype of `Any`, so it doesn't
// match an `Any` case.
class \nosupertype\ N
  new val create() => None

actor Main
  new create(env: Env) =>
    let w: ((N val, U32) | U32) = (N, U32(2))
    match w
    | let a: Any val => env.out.print("any: matched")
    else
      env.out.print("any: no match")
    end
