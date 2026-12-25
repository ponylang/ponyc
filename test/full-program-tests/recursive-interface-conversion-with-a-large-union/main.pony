// The compiler accepts the conversion in Convert for the type parameters. It
// has to accept it for a type argument with many members too, though comparing
// that with itself takes many more checks. Otherwise the calls through the
// interface don't find their methods. An exhaustive match on the converted
// value depends on the same answer.
primitive P00
primitive P01
primitive P02
primitive P03
primitive P04
primitive P05
primitive P06
primitive P07
primitive P08
primitive P09
primitive P10
primitive P11
primitive P12
primitive P13
primitive P14
primitive P15
primitive P16
primitive P17
primitive P18
primitive P19
primitive P20
primitive P21
primitive P22
primitive P23
primitive P24
primitive P25
primitive P26
primitive P27
primitive P28
primitive P29

type Large is
  ( P00 | P01 | P02 | P03 | P04 | P05 | P06 | P07 | P08 | P09
  | P10 | P11 | P12 | P13 | P14 | P15 | P16 | P17 | P18 | P19
  | P20 | P21 | P22 | P23 | P24 | P25 | P26 | P27 | P28 | P29 )

interface val Has[A]
  fun get(): (A | None)

interface val Changes[Q: Any val, R: Any val]
  fun a(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R)
  fun b(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R)
  fun bounded[Y: Has[Q] val](): Changes[Y, R]
  fun next(): Changes[Any val, R]
  fun name(): String

class val Changed[Q: Any val, R: Any val]
  new val create() => None
  fun a(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R) => x
  fun b(x: (Q, Q, Q, Q, R, R, R, R)): (Q, Q, Q, Q, R, R, R, R) => x
  fun bounded[Y: Has[Q] val](): Changed[Y, R] => Changed[Y, R]
  fun next(): Changed[Any val, R] => Changed[Any val, R]
  fun name(): String => "changed"

class val Other
  let text: String = "other"

primitive Convert[Q: Any val, R: Any val]
  fun apply(): Changes[Q, R] => Changed[Q, R]
  fun or_other(): (Changes[Q, R] | Other) => Changed[Q, R]

actor Main
  new create(env: Env) =>
    let c = Convert[Large, (Large | None)]()
    env.out.print(c.name())
    env.out.print(c.next().name())
    match \exhaustive\ Convert[(Large | None), Large].or_other()
    | let t: Changes[(Large | None), Large] =>
      env.out.print("match " + t.name())
    | let o: Other => env.out.print("match " + o.text)
    end
