// `consume tag` on an unconstrained type parameter gives a `tag`. Matching
// that `tag` against an `iso`, `ref` or `box` pattern must fail at run time
// for every kind of type argument, or the program could hold two live `iso`
// references or read through a `tag`.
class A
  var n: U64 = 0
  fun ref set(v: U64) => n = v

class B

type Pair is (A iso, None)

class H[X: A ref]
  var x: X
  new create(x': X) => x = consume x'
  // Inside a box method, the type argument is this->X, an arrow.
  fun box matched(): Bool => Readable[this->X](x)

primitive Readable
  fun apply[T](x: T): Bool =>
    let y = consume tag x
    match consume y
    | let r: A ref => true
    | let b: A box => true
    else
      false
    end

actor Main
  fun matched[T](x: T): Bool =>
    let y = consume tag x
    match consume y
    | let i: A iso => true
    | let i: (A iso | B iso) => true
    | (let i: A iso, let n: None) => true
    else
      false
    end

  new create(env: Env) =>
    var count: USize = 0
    if matched[A iso](recover iso A end) then count = count + 1 end
    if matched[(A iso | B iso)](recover iso A end) then count = count + 1 end
    if matched[(A iso, None)]((recover iso A end, None)) then
      count = count + 1
    end
    if matched[Pair]((recover iso A end, None)) then count = count + 1 end
    if H[A ref](A).matched() then count = count + 1 end
    env.out.print(count.string())
