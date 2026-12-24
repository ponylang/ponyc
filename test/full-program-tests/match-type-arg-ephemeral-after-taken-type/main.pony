// With A as C iso^, the second pattern of each match has a type that no pattern
// can have. The first case takes every value of it, so it is never tested.
//
// TODO(#3956): make these errors where the method is defined. A capture can't
// have a type that can be iso^ or trn^.
trait Tr
class C is Tr
class D is Tr
trait val Same
  fun eq(that: Any box): Bool => this is that
  fun ne(that: Any box): Bool => not eq(that)
primitive K is Same
primitive L is Same

primitive P
  fun alone[A](make: {(): A^} val): String =>
    match make()
    | let c: C tag => "C"
    | let r: A => "A"
    end

  fun in_tuple[A](make: {(): (A^, Bool)} val): String =>
    match make()
    | (let c: C tag, true) => "C"
    | (let r: A, true) => "A"
    else
      "else"
    end

  // A value that is left can be a C as far as its type says.
  fun beside_trait[A, B](make: {(): (A^ | B^)} val): String =>
    match make()
    | let c: C tag => "C"
    | let r: A => "A"
    else
      "else"
    end

  // The eq of K takes any value, but K matches only K.
  fun beside_primitive[A](make: {(): (A^, (K | L))} val): String =>
    match make()
    | (let c: C tag, K) => "C K"
    | (let r: A, K) => "A K"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.alone[C iso^]({(): C iso^ => recover iso C end }))
    env.out.print(P.in_tuple[C iso^]({(): (C iso^, Bool) =>
      (recover iso C end, true) }))
    env.out.print(P.in_tuple[C iso^]({(): (C iso^, Bool) =>
      (recover iso C end, false) }))
    env.out.print(P.beside_trait[C iso^, Tr box]({(): (C iso^ | Tr box) => C }))
    env.out.print(P.beside_trait[C iso^, Tr box]({(): (C iso^ | Tr box) => D }))
    env.out.print(P.beside_primitive[C iso^]({(): (C iso^, (K | L)) =>
      (recover iso C end, K) }))
    env.out.print(P.beside_primitive[C iso^]({(): (C iso^, (K | L)) =>
      (recover iso C end, L) }))
