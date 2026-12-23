// C and D give both of T's type parameters types with the same type parameter.
// Each call must run the body that the guards select for the type argument.
use @pony_exitcode[None](code: I32)

trait val T[P: Any #any, Q: Any #any]
  fun f(t: P, u: Q): (I32, (Q | None)) => (1, None)
  fun f(t: P, u: Q): (I32, (Q | None)) iftype P <: U8 => (2, u)
  fun f(t: P, u: Q): (I32, (Q | None)) iftype Q <: U16 => (3, u)

  fun g[X: P](t: X, u: Q): (I32, (Q | None)) => (4, None)
  fun g[X: P](t: X, u: Q): (I32, (Q | None)) iftype P <: Any val => (5, u)

primitive C[P: Any #any] is T[P, P]

primitive D[P: Any #any] is T[P, Array[P] ref]

trait val V[P: Any #any]
  fun v(): T[P, P] => object val is T[P, P] end

primitive E[P: Any #any] is V[P]

class R

actor Main
  new create(env: Env) =>
    let array = Array[U8]
    var code: I32 = 0

    code = code + check(C[U8].f(1, 7), 2, U8(7), 1)
    code = code + check(C[U16].f(1, 7), 3, U16(7), 2)
    code = code + check(C[U32].f(1, 7), 1, None, 4)
    code = code + check(C[String].g[String]("a", "b"), 5, "b", 8)
    code = code + check(C[R].g[R](R, R), 4, None, 16)
    code = code + check(D[U8].f(1, array), 2, array, 32)
    code = code + check(E[U16].v().f(1, 7), 3, U16(7), 64)
    @pony_exitcode(code)

  fun tag check(result: (I32, Any), body: I32, value: Any, bit: I32): I32 =>
    if (result._1 == body) and (result._2 is value) then bit else 0 end
