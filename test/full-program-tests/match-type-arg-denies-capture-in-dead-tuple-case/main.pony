// None provides Stringable, so with A as Stringable the first cases take each
// tuple that has a None. The case for None would be unsafe if a value reached
// it: it is left out because none does. A tuple's elements are unions here, so
// the compiler has to look at each combination of their members.
class Failure
class C
class E is I
trait I

type Opt[A] is (A | None | Failure)

primitive P
  fun two_unions[A](x: ((A | None | Failure), (U8 | None))): String =>
    match x
    | (let a: A!, let u: U8) => "value u8"
    | (let a: A!, None) => "value none"
    | (None, _) => "none"
    | (let e: Failure, _) => "failure"
    end

  fun bools[A](x: ((A | None | Failure), Bool)): String =>
    match x
    | (let a: A!, true) => "value true"
    | (let a: A!, false) => "value false"
    | (None, _) => "none"
    | (let e: Failure, _) => "failure"
    end

  fun with_else[A](x: ((A | None | Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, _) => "none"
    else
      "failure"
    end

  fun wide_second[A](x: ((A | None | Failure), Any val)): String =>
    match x
    | (let a: A!, let n: Any val) => "value"
    | (None, let u: U8) => "none"
    | (None, _) => "none any"
    | (let e: Failure, _) => "failure"
    end

  fun other_second[A](x: ((A | None | Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, let s: Stringable) => "none"
    | (let e: Failure, _) => "failure"
    end

  fun alias[A](x: (Opt[A], U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (let o: None, _) => "none"
    | (let e: Failure, _) => "failure"
    end

  fun first_takes_c[A](x: ((A | C ref), U8)): String =>
    match x
    | (let c: C box, let n: U8) => "C"
    | (let i: I ref, let n: U8) => "I"
    else
      "else"
    end

  fun one_bool[A](x: (Bool, (A | C ref))): String =>
    match x
    | (true, let c: C box) => "true"
    | (true, let c: C ref) => "true again"
    else
      "else"
    end

trait Tr[A]
  fun g(x: ((A | None | Failure), U8)): String =>
    match x
    | (let a: A!, let n: U8) => "value"
    | (None, _) => "none"
    | (let e: Failure, _) => "failure"
    end

class K is Tr[Stringable]

actor Main
  new create(env: Env) =>
    env.out.print(P.two_unions[Stringable]((U8(1), U8(1))))
    env.out.print(P.two_unions[Stringable]((None, None)))
    env.out.print(P.two_unions[Stringable]((Failure, U8(1))))
    env.out.print(P.two_unions[Stringable]((Failure, None)))
    env.out.print(P.bools[Stringable]((U8(1), true)))
    env.out.print(P.bools[Stringable]((None, false)))
    env.out.print(P.bools[Stringable]((Failure, true)))
    env.out.print(P.with_else[Stringable]((None, 1)))
    env.out.print(P.with_else[Stringable]((Failure, 1)))
    env.out.print(P.wide_second[Stringable]((None, U8(1))))
    env.out.print(P.wide_second[Stringable]((Failure, U8(1))))
    env.out.print(P.other_second[Stringable]((None, 1)))
    env.out.print(P.other_second[Stringable]((Failure, 1)))
    env.out.print(P.alias[Stringable]((None, 1)))
    env.out.print(P.alias[Stringable]((Failure, 1)))
    env.out.print(P.first_takes_c[E val]((recover val E end, 1)))
    env.out.print(P.first_takes_c[E val]((C, 1)))
    env.out.print(P.one_bool[C box]((true, C)))
    env.out.print(P.one_bool[C box]((false, C)))
    env.out.print(K.g((None, 1)))
    env.out.print(K.g((Failure, 1)))
