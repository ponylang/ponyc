// A bare lambda type that the compiler can't relate to another one (see
// codegen-trace-undecided-bare-lambda). If a (Two, (C, D)) matches the Any trn
// too, the program can write to its C, so the C is mutable. Otherwise, it's
// immutable.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

class C
class D

actor Main
  var _held:
    ( (Three, Any trn)
    | (Three, (C val, D ref))
    | (Two, (C val, D ref))
    | None ) = None

  new create(env: Env) =>
    None
