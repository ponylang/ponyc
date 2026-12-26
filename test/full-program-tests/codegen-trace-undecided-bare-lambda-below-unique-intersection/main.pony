// Like codegen-trace-undecided-bare-lambda-below-unique-interface, with a trn
// intersection of empty interfaces.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

interface Empty

class C
class D

actor Main
  var _held:
    ( (Three, (Any trn & Empty trn))
    | (Three, (C val, D ref))
    | (Two, (C val, D ref))
    | None ) = None

  new create(env: Env) =>
    None
