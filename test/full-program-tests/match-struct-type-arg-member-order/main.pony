// S[(T1 & T2)] and S[(T2 & T1)] are the same type, but each has a type
// descriptor of its own. A pattern of one must match a value of the other
// inside a boxed tuple.
trait T1
trait T2

struct S[A]
  var x: U64 = 7

actor Main
  new create(env: Env) =>
    env.out.print(f((S[(T1 & T2)], 1)))
    env.out.print(f((S[(T2 & T1)], 1)))
    env.out.print(f(None))

  fun f(x: ((S[(T1 & T2)] ref, U8) | None)): String =>
    match x
    | (let s: S[(T2 & T1)] ref, let n: U8) => "S " + s.x.string()
    else
      "None"
    end
