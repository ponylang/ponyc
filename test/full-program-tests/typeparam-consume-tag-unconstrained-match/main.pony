// `consume tag` on an unconstrained type parameter gives a `tag`. The
// compiler accepts `ref` and `box` captures of that `tag` (#3956). They must
// never match at run time, for any kind of type argument, or the program
// could read or write through a `tag`. Once #3956 makes these captures compile
// errors, check this some other way.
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
    if Readable[A iso](recover iso A end) then count = count + 1 end
    if Readable[(A iso | B iso)](recover iso A end) then count = count + 1 end
    if Readable[(A iso, None)]((recover iso A end, None)) then
      count = count + 1
    end
    if Readable[Pair]((recover iso A end, None)) then count = count + 1 end
    if H[A ref](A).matched() then count = count + 1 end
    env.out.print(count.string())
