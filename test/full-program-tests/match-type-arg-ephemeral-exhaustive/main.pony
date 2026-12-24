// A pattern can't have the type C iso^ or C trn^, because the value in the
// match operand would then have two references. The compiler accepts let a: A
// for an unconstrained A, and these type arguments give it such a type.
// Without the error, no case would take a C, and the match has no else.
class C

class Src[A]
  let _make: {(): A^} val
  var _n: USize = 0

  new create(make: {(): A^} val) => _make = make

  fun ref next(): (A^ | None) =>
    _n = _n + 1
    if (_n % 2) == 1 then _make() else None end

primitive P[A]
  fun f(x: Src[A] ref): String =>
    match \exhaustive\ x.next()
    | let n: None => "none"
    | let a: A => "some"
    end

actor Main
  new create(env: Env) =>
    let s = Src[C iso^]({(): C iso^ => recover iso C end })
    env.out.print(P[C iso^].f(s))
    let t = Src[C trn^]({(): C trn^ => recover trn C end })
    env.out.print(P[C trn^].f(t))
