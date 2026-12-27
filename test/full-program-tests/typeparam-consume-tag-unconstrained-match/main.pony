// `consume tag` on a non-bare type parameter (`ConsumeTag`) forwards `T tag`
// into an unconstrained type parameter (`Readable`), where `ref` and `box`
// captures still compile (#3956). They must never match at run time, for any
// kind of type argument, or the program could read or write through a `tag`.
class A
  var n: U64 = 0
  fun ref set(v: U64) => n = v

class B

type Pair is (A iso, None)

class H[X: A ref]
  var x: X
  new create(x': X) => x = consume x'
  // Inside a box method, the type argument is this->X, an arrow.
  fun box matched(): Bool => ConsumeTag[this->X](x)

primitive ConsumeTag
  fun apply[T: Any #any](x: T): Bool =>
    let y = consume tag x
    Readable[T tag](consume y)

primitive Readable
  fun apply[T](x: T): Bool =>
    match x
    | let r: A ref => true
    | let b: A box => true
    | let u: (A ref | B ref) => true
    | let u: (A box | B box) => true
    | (let r: A ref, let n: None) => true
    | (let b: A box, let n: None) => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    var count: USize = 0
    if ConsumeTag[A iso](recover iso A end) then count = count + 1 end
    if ConsumeTag[(A iso | B iso)](recover iso A end) then count = count + 1 end
    if ConsumeTag[(A iso, None)]((recover iso A end, None)) then
      count = count + 1
    end
    if ConsumeTag[Pair]((recover iso A end, None)) then count = count + 1 end
    if H[A ref](A).matched() then count = count + 1 end
    env.out.print(count.string())
