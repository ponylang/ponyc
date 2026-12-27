// The lambda takes types from a method that doesn't have its last parameters,
// if no method has as many as the lambda.
primitive P
  fun one(f: {(): U32} val): U32 => f()
  fun two(f: ({(): U32} val | {(U8, U8, U8): U32} val)): U32 =>
    match f
    | let g: {(): U32} val => g()
    else 0
    end
  fun three(f: ({(U8, U32): U32} val | {(U8): U32} val)): U32 =>
    match f
    | let g: {(U8, U32): U32} val => g(1, 1)
    | let g: {(U8): U32} val => g(1)
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.one({(a: U32 = 3): U32 => a }).string())
    env.out.print(P.two({(a: U32 = 4) => a }).string())
    env.out.print(P.three({(a, b: U32 = 7) => a.u32() + b }).string())
