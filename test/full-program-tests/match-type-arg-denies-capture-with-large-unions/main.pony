// The type arguments make tuples with 867, 288 and 324 combinations of element
// types. A case that takes every value of an element doesn't need them apart.
// So the compiler finds that no value reaches the unsafe case for None, and
// that the cases of exhaustive() and Cell.show() take every value.
primitive A0
primitive A1
primitive A2
primitive A3
primitive A4
primitive A5
primitive A6
primitive A7
primitive A8
primitive A9
primitive A10
primitive A11
primitive A12
primitive A13
primitive A14
primitive A15
primitive A16
type As is (A0 | A1 | A2 | A3 | A4 | A5 | A6 | A7 | A8 | A9 | A10 | A11 | A12
  | A13 | A14 | A15 | A16)
type Bs is (A0 | A1 | A2 | A3 | A4 | A5 | A6 | A7 | A8 | A9 | A10 | A11)

class val Failure

primitive P
  fun dead_case[A, B: Any val, C: Any val](
    x: ((A | None | Failure), B, C)): String
  =>
    match x
    | (let a: A!, let b: B, let c: C) => "a"
    | (None, _, _) => "none"
    | (let f: Failure, _, _) => "failure"
    end

  fun exhaustive[A: Any val, B: Any val](x: (A, B, (U8 | String))): String =>
    match \exhaustive\ x
    | (let a: A, let b: B, let c: U8) => "u8"
    | (let a: A, let b: B, let c: String) => "string"
    end

class Cell[A: Any val, B: Any val]
  let k: (A | None)
  let v: (B | None)

  new create(k': (A | None), v': (B | None)) =>
    k = k'
    v = v'

  fun show(): String =>
    match (k, v)
    | (let a: A, let b: B) => "both"
    | (None, let b: B) => "value"
    | (let a: A, None) => "key"
    | (None, None) => "empty"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.dead_case[Stringable, As, As]((None, A1, A2)))
    env.out.print(P.dead_case[Stringable, As, As]((Failure, A1, A2)))
    env.out.print(P.exhaustive[Bs, Bs]((A1, A2, U8(1))))
    env.out.print(P.exhaustive[Bs, Bs]((A1, A2, "s")))
    env.out.print(Cell[As, As](A1, None).show())
    env.out.print(Cell[As, As](None, None).show())
