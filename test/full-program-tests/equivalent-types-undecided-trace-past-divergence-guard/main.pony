// Two and Three are one type, and so are G[Two] and G[Three]. The type checker
// can't compare them, because it takes too many steps, but it can compare Mid
// with each, so a G[Three] can become a G[Two] through that.
// _any can hold Holder's own G[Three] ref, whose fields the trace has to read,
// and Main's G[Three] as a G[Two] tag, whose fields it can't read. The check of
// G[Three] against G[Two] stops, so the compiler can't choose between an opaque
// and a mutable trace, and this is an error.

interface Mid
  fun turn(): Mid
  fun swap(): Mid

interface R5[A, B, C, D, E]
  fun turn(): R5[B, C, D, E, A]
  fun swap(): R5[B, A, C, D, E]

interface R3[A, B, C]
  fun turn(): R3[B, C, A]
  fun swap(): R3[B, A, C]

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]

class G[T]
  var s: String ref = String

actor Holder
  var _any: (G[Two] tag | Any ref) = G[Three]

  be hold(x: G[Two] tag) =>
    _any = x

actor Main
  new create(env: Env) =>
    let mine: G[Three] ref = G[Three]
    let one: G[Mid] tag = mine
    let two: G[Two] tag = one
    Holder.hold(two)
