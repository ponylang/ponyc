// The program of match-struct-type-arg-member-order-ephemeral-last, with the
// type argument that has ^ first.
class X
class Y

struct S[A: #any*]
  var v: A!
  new create(v': A!) => v = consume v'

primitive P
  fun f(x: ((S[(Y iso | X iso)] ref, U8) | (S[String] ref, U8))): String =>
    match x
    | (let s: S[(X iso | Y iso)] ref, let n: U8) => "xy"
    | (let s: S[String] ref, let n: U8) => "string " + s.v
    end

actor Main
  new create(env: Env) =>
    env.out.print(Array[S[(Y iso^ | X iso^)]].size().string())
    env.out.print(P.f((S[(Y iso | X iso)](recover X end), 1)))
    env.out.print(P.f((S[String]("s"), 1)))
