// The compiler can't compare these type arguments with themselves by their
// structure. A struct has no descriptor, so the types alone decide each case.
class N0
class N1
class N2
class N3
class N4
class N5
class N6
class N7
type E0 is (N0 | N1 | Array[E0] | Array[E1])
type E1 is (N2 | N3 | Array[E1] | Array[E2])
type E2 is (N4 | N5 | Array[E2] | Array[E3])
type E3 is (N6 | N7 | Array[E3] | Array[E0])
struct S[T]
  var n: U8 = 7

struct WithEq[T]
  fun eq(that: WithEq[T] box): Bool => true

class W[T]
  fun capture(x: S[Array[Array[T]]] box): String =>
    match x
    | let s: S[Array[Array[T]]] box => "S " + s.n.string()
    else
      "else"
    end

  fun tuple(x: (S[Array[Array[T]]] box, (U8 | None))): String =>
    match x
    | (let s: S[Array[Array[T]]] box, let n: U8) => "S U8"
    | (let s: S[Array[Array[T]]] box, None) => "S None"
    end

  fun literal(x: (S[Array[Array[T]]] box, U8)): String =>
    match x
    | (let s: S[Array[Array[T]]] box, 1) => "S 1"
    else
      "else"
    end

  fun value(x: WithEq[Array[Array[T]]] box): String =>
    match x
    | WithEq[Array[Array[T]]] => "equal"
    else
      "else"
    end

  fun run(env: Env) =>
    env.out.print(capture(S[Array[Array[T]]]))
    env.out.print(tuple((S[Array[Array[T]]], 1)))
    env.out.print(literal((S[Array[Array[T]]], 1)))
    env.out.print(value(WithEq[Array[Array[T]]]))

actor Main
  new create(env: Env) =>
    W[U8].run(env)
    W[E0].run(env)
