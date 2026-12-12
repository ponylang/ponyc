// A and A2 stand for the same type. Their recursion rotates four type
// arguments, so checking one against the other comes back to the first
// order after four levels, and the check closes on itself.

type A[X1, X2, X3, X4] is (X1 | Array[A[X2, X3, X4, X1]])
type A2[X1, X2, X3, X4] is (X1 | Array[A2[X2, X3, X4, X1]])

actor Main
  new create(env: Env) =>
    let a: A[U8, U16, U32, U64] = U8(1)
    let b: A2[U8, U16, U32, U64] = a
