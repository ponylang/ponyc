// None provides Stringable, so with A as Stringable the first case takes every
// value, a None too, and no value reaches the second case. Matching a box as a
// None val isn't safe, but a case that no value reaches is left out. The same
// goes for Any box. In Either, the first case takes a Cat and the second takes
// a None, so no value reaches the third.
class Opt[A]
  fun show(v: (A | None)): String =>
    match \exhaustive\ consume v
    | let a: A => "some"
    | None => "none"
    end

class Either[A, B]
  fun show(v: (A | B | None)): String =>
    match \exhaustive\ consume v
    | let a: A => "left"
    | let b: B => "right"
    | None => "none"
    end

class Cat

actor Main
  new create(env: Env) =>
    env.out.print(Opt[Stringable].show(U8(3)))
    env.out.print(Opt[Stringable].show(None))
    env.out.print(Opt[Any box].show("x"))
    env.out.print(Opt[U8].show(None))
    env.out.print(Either[Cat box, Stringable].show(Cat))
    env.out.print(Either[Cat box, Stringable].show(None))
