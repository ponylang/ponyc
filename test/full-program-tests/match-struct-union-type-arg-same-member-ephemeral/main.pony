// T is an I, so S[(T iso | I iso)] and S[I iso] are the same type. Holder
// makes the compiler meet S[(T iso^ | I iso^)] first, which has the same type
// descriptor as S[(T iso | I iso)]. The pattern must match that struct:
// without it, the value would go to the case for S[String] and be read as one.
trait I
class T is I
  let n: U64 = 0x4141414141

struct S[A]
  var v: A
  new create(v': A) => v = consume v'

class Holder[A: Any #any]
  let arr: Array[S[(A^ | I iso^)]] = Array[S[(A^ | I iso^)]]

primitive Q[A: Any #any]
  fun mk(a: A): (S[(A | I iso)], U8) => (S[(A | I iso)](consume a), 1)

primitive P
  fun exhaustive(x: ((S[I iso] ref, U8) | (S[String] ref, U8))): String =>
    match x
    | (let s: S[I iso] ref, let n: U8) => "I"
    | (let s: S[String] ref, let n: U8) => "string " + s.v
    end

  fun with_else(x: ((S[I iso] ref, U8) | None)): String =>
    match x
    | (let s: S[I iso] ref, let n: U8) => "I"
    else
      "else"
    end

  fun more_members(x: ((S[(I iso | T iso)] ref, U8) | None)): String =>
    match x
    | (let s: S[(T iso | I iso)] ref, let n: U8) => "I"
    else
      "else"
    end

actor Main
  let h: Holder[T iso] = Holder[T iso]

  new create(env: Env) =>
    env.out.print(P.exhaustive(Q[T iso].mk(recover T end)))
    env.out.print(P.exhaustive((S[I iso](recover T end), 1)))
    env.out.print(P.exhaustive((S[String]("s"), 1)))
    env.out.print(P.with_else(Q[T iso].mk(recover T end)))
    env.out.print(P.more_members(Q[T iso].mk(recover T end)))
    env.out.print(P.more_members((S[(I iso | T iso)](recover T end), 1)))
    env.out.print(h.arr.size().string())
