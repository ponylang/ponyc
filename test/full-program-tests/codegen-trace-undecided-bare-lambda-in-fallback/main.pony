// The compiler can't decide whether R5 and R3 are the same type in a type
// argument, because the comparison takes too many steps. So the program takes
// the fallback in tracing (takes_fallback in gentrace.c). It also can't decide
// whether Two and Three are related (see codegen-trace-undecided-bare-lambda).
interface Mid
  fun turn(): Mid
  fun swap(): Mid

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]

type OfR5 is R5[U8, U16, U32, U64, U128]
type OfR3 is R3[U8, U16, U32]

class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

trait T1
class C1 is T1
  var s: String ref = String

trait T2
class C2 is T2
  var s: String ref = String

class G[A]
  var s: String ref = String

actor Main
  var _mid: (G[Mid] | None) = None
  var _r5: (G[OfR5] | None) = None

  // Opaque if both tuples match, and otherwise mutable.
  var _ref_or_tag: ((Two, G[OfR3] ref) | (Three, G[OfR3] tag) | None) = None

  // Mutable in both tuples.
  var _both_ref: ((Two, G[OfR3] ref) | (Three, G[OfR3] ref) | None) = None

  // The fallback traces the C1 as mutable for the first tuple, and as immutable
  // for the second one. Without the fallback, it's immutable for both.
  var _mutable_or_val: ((Two, (C1 trn | T1 val)) | (Three, C1 val) | None) =
    None

  // The fallback traces the C2 as mutable for both tuples. Without the
  // fallback, it's immutable for the first one.
  var _both_mutable: ((Two, (C2 trn | T2 val)) | (Three, C2 ref) | None) = None

  new create(env: Env) =>
    G[Mid]
    G[OfR5]
    G[OfR3]
    C1
    C2
