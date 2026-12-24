// Nothing here has a type argument. The receiver's capability decides what
// this->C is: with a ref receiver the operand can hold a C as a ref and as a
// val, and the match can't tell them apart.
class C

class D
  let _c: C = C
  let _v: C val = recover C end

  fun f(own: Bool): String =>
    let x: (this->C | C val | None) = if own then _c else _v end
    match x
    | let c: this->C => "own"
    else
      "other"
    end

actor Main
  new create(env: Env) =>
    let d: D = D
    env.out.print(d.f(true))
    env.out.print(d.f(false))
