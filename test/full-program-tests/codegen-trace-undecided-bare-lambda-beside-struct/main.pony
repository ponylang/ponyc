// The compiler can't decide whether Two and Three are related (see
// codegen-trace-undecided-bare-lambda). An Any can't hold a tuple with a
// struct. So an (S, C) beside a Two matches only the (S, C ref) there, and the
// C is mutable whichever of the two lambda types a value has.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

struct S
class C

actor Main
  var _held:
    ((Two, (Any tag | (S, C ref))) | (Three, ((S, C ref) | None)) | None) = None

  new create(env: Env) =>
    C
