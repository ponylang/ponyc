// How the garbage collector traces an element depends on whether a K can be
// a T[X iso, ...]. With 9 iso types in type arguments, the compiler can't check
// every form of the types with and without a ^.
class X
class G[A]
trait T[A, B, C, D, E, F, H, I, J]

class K is
  T[X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^, X iso^]

class L is T[X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso]

actor Main
  let _array: Array[(T[X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso,
    X iso] ref | K tag)] = _array.create()
  var _with: (T[X iso^, X iso, X iso, X iso, X iso, X iso, X iso, X iso, X iso]
    | None) = None
  var _g_eph: (G[X iso^] | None) = G[X iso^]
  var _g_plain: (G[X iso] | None) = G[X iso]

  new create(env: Env) =>
    _array.push(K)
    _array.push(L)
