// How the garbage collector traces an element depends on whether a K can be a
// T[Rec[X iso]]. Rec refers to itself, so the compiler can't check every form of
// the types with and without a ^.
class X
class G[A]
type Rec[A] is (A | Array[Rec[A]])
trait T[A]

class K is T[Rec[X iso^]]

class L is T[Rec[X iso]]

actor Main
  let _array: Array[(T[Rec[X iso]] ref | K tag)] = _array.create()
  var _g_eph: (G[X iso^] | None) = G[X iso^]
  var _g_plain: (G[X iso] | None) = G[X iso]

  new create(env: Env) =>
    _array.push(K)
    _array.push(L)
