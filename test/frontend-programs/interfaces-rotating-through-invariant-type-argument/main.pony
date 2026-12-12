// I and J have the same method. Its result rotates four type arguments
// inside Array, whose type argument is invariant, so each level checks the
// element types in both directions. The check comes back to the first order
// after four levels and closes on itself.

interface I[X1, X2, X3, X4]
  fun f(): Array[I[X2, X3, X4, X1]]

interface J[X1, X2, X3, X4]
  fun f(): Array[J[X2, X3, X4, X1]]

actor Main
  new create(env: Env) =>
    None

  fun g(j: J[U8, U16, U32, U64]): I[U8, U16, U32, U64] =>
    j
