// Bump[X iso] can take the K tag as a T[X iso] ref, because K is a T[X iso^].
// It can also take an L, so the compiler can't leave the case out.
class X

trait T[A: Any #any*]
  fun ref bump()

class K is T[X iso^]
  fun ref bump() => None

class L is T[X iso]
  fun ref bump() => None

primitive Bump[B: Any #any]
  fun apply(x: (K tag | L ref)): Bool =>
    match x
    | let t: T[B] ref => t.bump(); true
    else
      false
    end

actor Main
  new create(env: Env) =>
    Bump[X iso](K)
