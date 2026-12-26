// The compiler can't decide whether Two and Three are related (see
// codegen-trace-undecided-bare-lambda). The program compiles, because the
// answer doesn't change how the garbage collector traces a value that is beside
// a Two. `_any` has the union that needs the answer. It's an array that the
// program doesn't use, so its own tuple types aren't checked. `_numbers` and
// `_struct` add the tuple types that are checked: one has a tuple of numbers
// beside the Two, and the other has a tuple with a struct, which an Any can't
// hold.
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
  var _numbers: ((Two, ((U8, U8) | None)) | None) = None
  var _struct: ((U8, (Two, (S, C))) | None) = None
  let _any: Array[((Two, Any ref) | (Three, Any tag) | None)] = _any.create()

  new create(env: Env) =>
    C
    let numbers: ((U8, U8) | None) = (1, 2)
