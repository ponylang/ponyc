// The two holders differ only in the order of an intersection's members. A
// value of the intersection has both types, so code can read it as a T even
// where the check against LoopI stops before it decides. The order must not
// change that: both holders compile. The type arguments of G differ only in
// ^, which makes the compiler choose each member's trace from what code can
// read out of the holder.
primitive P1
class W[X]

interface LoopI
  fun f(): LoopI

trait T
trait U
trait V

class C is (T & LoopI)
  fun f(): LoopI => C

class D is V

class GrowBare[A] is (T & U)
  fun f(): GrowBare[W[A]] => GrowBare[W[A]]

class G[A]
  new create() => None

type A1 is ((T ref & LoopI ref) | V tag | U ref)
type A2 is ((LoopI ref & T ref) | V tag | U ref)

class Holder
  let a: A1
  let b: A2

  new create(a': A1, b': A2) =>
    a = a'
    b = b'

actor Main
  new create(env: Env) =>
    take(recover iso Holder(C, C) end)
    take(recover iso Holder(D, D) end)
    take(recover iso Holder(GrowBare[P1], GrowBare[P1]) end)
    G[W[U8] iso]
    G[W[U8] iso^]

  be take(x: Holder iso) => None
