// The compiler can't decide whether Two and Three are related (see
// codegen-trace-undecided-bare-lambda). The program compiles, because each
// value matches a tuple with an Any ref for certain. So an object beside the
// lambda is mutable with each answer. The tuples with an Any can hold each
// other and themselves, so the search for an object in one of them must not go
// on forever.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

actor Main
  var _held:
    ( (Two, Any ref)
    | (Three, Any ref)
    | (Two, (Any val, U8))
    | (Two, (Any val, U16))
    | (Two, (Any val, U32))
    | (Two, (Any val, U64))
    | (Two, (Any val, I8))
    | (Two, (Any val, I16))
    | (Two, (U8, Any val))
    | (Two, (U16, Any val))
    | None ) = None

  new create(env: Env) =>
    let numbers: Any val = (U8(1), U8(1))
    let a: Any val = (numbers, U8(1))
    let b: Any val = (numbers, U16(1))
    let c: Any val = (numbers, U32(1))
    let d': Any val = (numbers, U64(1))
    let e: Any val = (numbers, I8(1))
    let f: Any val = (numbers, I16(1))
