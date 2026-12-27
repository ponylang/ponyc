// A K is a T[B] when B is an X iso^. So the case could take a K tag as a ref,
// and the method is an error, whatever type argument the program gives it.
class X

trait T[A: Any #any*]
  fun ref bump()

class K is T[X iso^]
  fun ref bump() => None

class L is T[X iso]
  fun ref bump() => None

primitive Bump[B: Any #any*]
  fun apply(x: (K tag | L ref)): Bool =>
    match x
    | let t: T[B] ref => t.bump(); true
    else
      false
    end

actor Main
  new create(env: Env) =>
    Bump[X iso](K)
