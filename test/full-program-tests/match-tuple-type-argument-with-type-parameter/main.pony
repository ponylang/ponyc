// A tuple type argument with an unconstrained type parameter element could
// equal a type parameter constrained by `Any val`, or by a union that holds
// `Any val`, so the pattern can match.
class \nosupertype\ N

class Box[T]
  new val create() => None

primitive G
  fun m[X: Any val, A](b: Box[X] val): Bool =>
    match b
    | let bb: Box[(A, U32)] val => true
    else
      false
    end

  fun u[X: (Any val | N val), A](b: Box[X] val): Bool =>
    match b
    | let bb: Box[(A, U32)] val => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    let b: Box[(U32, U32)] val = Box[(U32, U32)]
    env.out.print(G.m[(U32, U32), U32](b).string())
    env.out.print(G.u[(U32, U32), U32](b).string())
