// A and A2 stand for the same type. Their recursion swaps the type
// arguments, so checking one against the other alternates between
// [U8, U16] and [U16, U8], and the check closes on itself.

type A[X1, X2] is (X1 | Array[A[X2, X1]])
type A2[X1, X2] is (X1 | Array[A2[X2, X1]])

actor Main
  new create(env: Env) =>
    let a: A[U8, U16] = U8(1)
    let b: A2[U8, U16] = a
