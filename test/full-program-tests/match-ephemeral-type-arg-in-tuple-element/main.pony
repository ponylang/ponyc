// With A as C iso^, the case's first element has the type C iso^, which no
// variable can have. The error is for the element, as for a whole pattern.
class C
class D

class Src[A]
  let _make: {(): A^} val
  new create(make: {(): A^} val) => _make = make
  fun ref next(): ((A^, U8) | None) => (_make(), 1)

primitive P[A]
  fun f(x: Src[A] ref): String =>
    match \exhaustive\ x.next()
    | let n: None => "none"
    | (let a: A, let u: U8) => "some"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P[C iso^].f(Src[C iso^]({(): C iso^ => recover iso C end })))
