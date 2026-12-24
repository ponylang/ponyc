// The type arguments of G differ only in ^, so trace functions test a value
// against each member of its holder, and the compiler chooses the trace for a
// member from what code can read out of the holder.
// Here that choice, for the argument of a behaviour, rests on whether a LoopI
// can be a GrowBare[P1], and that check stops before it decides: GrowBare's
// method uses it with ever larger type arguments. No match is needed for the
// error.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

class GrowBare[X]
  fun f(): GrowBare[W[X]] => GrowBare[W[X]]

class G[X]
  new create() => None

actor Main
  new create(env: Env) =>
    take(GrowBare[P1])
    G[W[U8] iso]
    G[W[U8] iso^]

  be take(x: (GrowBare[P1] tag | LoopI val)) => None
