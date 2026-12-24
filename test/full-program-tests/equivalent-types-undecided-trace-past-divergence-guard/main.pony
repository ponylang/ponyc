// Two and Three are one type, and so are G[Two] and G[Three]. The type checker
// can't compare them, because it stops after a number of nested levels, but it
// can compare One with each, so a G[Three] can become a G[Two] through that.
// _any can hold Holder's own G[Three] ref, whose fields the trace has to read,
// and Main's G[Three] as a G[Two] tag, whose fields it can't read. The check of
// G[Three] against G[Two] stops, so the compiler can't choose between an opaque
// and a mutable trace, and this is an error.

class val A
class val Box[T]

type One is (A | Box[One])
type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

class G[T]
  var s: String ref = String

actor Holder
  var _any: (G[Two] tag | Any ref) = G[Three]

  be hold(x: G[Two] tag) =>
    _any = x

actor Main
  new create(env: Env) =>
    let mine: G[Three] ref = G[Three]
    let one: G[One] tag = mine
    let two: G[Two] tag = one
    Holder.hold(two)
