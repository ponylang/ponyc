// The methods of a union's members have the same parameter types only for some
// capabilities of the receiver. For a ref, this->String ref is String ref. The
// exit code is the number of the first check that fails, or 100.
use @pony_exitcode[None](code: I32)

class Holder[A]
  let n: USize
  new create(n': USize) => n = n'

class C
  fun f(x: Holder[this->String ref] ref): USize => x.n + 10
  fun g[A: Holder[this->String ref] ref](a: A): USize => a.n + 100
  fun v(x: Holder[this->String ref] ref): USize => x.n + 1000

class D
  fun f(x: Holder[String ref] ref): USize => x.n + 20
  fun g[A: Holder[String ref] ref](a: A): USize => a.n + 200
  fun v(x: Holder[String val] ref): USize => x.n + 2000

primitive Calls
  // With a type argument, the receiver is a class or the union.
  fun generic[A: (C ref | D ref)](a: A): USize => a.f(Holder[String ref](5))

actor Main
  var _failed: I32 = 0
  var _count: I32 = 0

  new create(env: Env) =>
    let c: (C ref | D ref) = C
    let d: (C ref | D ref) = D
    check(c.f(Holder[String ref](1)) == 11)
    check(d.f(Holder[String ref](2)) == 22)
    check(c.g[Holder[String ref] ref](Holder[String ref](3)) == 103)
    check(d.g[Holder[String ref] ref](Holder[String ref](4)) == 204)

    let cv: (C val | D val) = recover C end
    let dv: (C val | D val) = recover D end
    check(cv.v(Holder[String val](1)) == 1001)
    check(dv.v(Holder[String val](2)) == 2002)

    check(Calls.generic[(C ref | D ref)](c) == 15)
    check(Calls.generic[(C ref | D ref)](d) == 25)
    check(Calls.generic[D ref](D) == 25)

    let f = c~f()
    check(f(Holder[String ref](7)) == 17)

    @pony_exitcode(if _failed == 0 then 100 else _failed end)

  fun ref check(ok: Bool) =>
    _count = _count + 1
    if (not ok) and (_failed == 0) then _failed = _count end
