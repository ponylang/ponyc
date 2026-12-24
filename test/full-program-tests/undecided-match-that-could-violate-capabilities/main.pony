// Two and Three are one type, because each is the same as Mid, and so are
// G[Two] and G[Three]. ponyc can't compare Two and Three, because it takes too
// many steps. A match can't tell a G[Three] ref in _any from a G[Two] tag,
// whose fields Main can't read.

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

actor Main
  var _any: (G[Two] tag | Any ref)

  new create(env: Env) =>
    let one: G[Mid] = G[Mid]
    let g: G[Two] tag = one
    _any = g
    match _any
    | let g': G[Three] ref => g'.s.append("text")
    end
