// Each match has a case for each value, so it needs no else. With A as C ref, the
// eq of the primitive takes a ref, which the primitive can't safely be. The case
// can't be generated, and without it, no case takes the primitive.
trait Tv
class C
class D

primitive K[A: Any #read] is Tv
  fun eq(that: A->Tv ref): Bool => this is that
  fun ne(that: A->Tv ref): Bool => not eq(that)

trait Same[A: Any #read]
  fun eq(that: A->Any ref): Bool => this is that
  fun ne(that: A->Any ref): Bool => not eq(that)

primitive Provided[A: Any #read] is Same[A]

primitive P
  fun f[A: Any #read](x: (K[A] | D val)): String =>
    match x
    | K[A] => "K"
    | let d: D val => "D"
    end

  fun last_case[A: Any #read](x: (Provided[A] | U8)): String =>
    match x
    | let n: U8 => "U8"
    | Provided[A] => "Provided"
    end

  fun in_tuple[A: Any #read](x: (K[A] | D val), y: Bool): String =>
    match \exhaustive\ (x, y)
    | (K[A], true) => "K true"
    | (K[A], false) => "K false"
    | (let d: D val, let b: Bool) => "D"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[C ref](K[C ref]))
    env.out.print(P.last_case[C ref](Provided[C ref]))
    env.out.print(P.in_tuple[C ref](K[C ref], true))
