// The compiler can't decide whether QQ[P1] to QQ[P4] provide LoopI. The error
// for Holder names one of them, always the same.
class W[X]
primitive P1
primitive P2
primitive P3
primitive P4

interface I
  fun o(): U32

interface LoopI
  fun f(): LoopI

class QQ[X]
  fun f(): QQ[W[X]] => QQ[W[X]]
  fun o(): U32 => 1

class G[X]
  new create() => None

class Holder
  let h: (I ref | LoopI tag)
  new create(h': (I ref | LoopI tag)) => h = h'

actor Main
  new create(env: Env) =>
    take(recover iso Holder(QQ[P1]) end)
    take(recover iso Holder(QQ[P2]) end)
    take(recover iso Holder(QQ[P3]) end)
    take(recover iso Holder(QQ[P4]) end)
    G[W[U8] iso]
    G[W[U8] iso^]

  be take(x: Holder iso) => None
