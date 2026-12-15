use @pony_exitcode[None](code: I32)

primitive P
  fun add(a: U64, b: U64 = 0): U64 => a + b
  fun default(a: U64 = (let k: U64 = 4; k + 1)): U64 => a

trait Doubler
  fun double(a: U64): U64 => P.add((let k: U64 = a; k), (let k: U64 = a; k))

class Cell is Doubler
  var total: U64 = 0
  new create() => None
  fun ref update(i: U64, value: U64) => total = i + value
  fun read(): U64 => total
  fun dispose() => None

class Counter
  // Each initialiser is its own scope, so the two can use the same name. The
  // constructors can use it too.
  let first: U64 = (let x: U64 = 10; x * 2)
  let second: U64 = P.add(let x: U64 = 1; x, first)
  var third: U64 = 0

  new create(x: U64) =>
    third = x

  new other() =>
    let x: U64 = 7
    third = x

class Iter
  var _n: U64
  new create(n: U64) => _n = n
  fun has_next(): Bool => _n > 0
  fun ref next(): U64 => _n = _n - 1

actor Main
  new create(env: Env) =>
    // Sub-expressions that are next to each other use the same name, and the
    // name is free again after them.
    let a: U64 = (let t: U64 = 1; t) + (let t: U64 = 2; t)
    let b = P.add((let t: U64 = 3; t), (let t: U64 = 4; t))
    let c = ((let t: U64 = 5; t), (let t: U64 = 6; t))
    let t: U64 = a + b + c._1 + c._2

    // A condition that declares a local is evaluated again before each
    // iteration.
    var loops: U64 = 0
    var left: U64 = 3
    while (let more = left > 0; left = left - 1; more) do
      loops = loops + 1
    end

    var sum: U64 = 0
    for v in (let from: U64 = 3; Iter(from)) do
      sum = sum + v
    end

    let m =
      match (let k: U64 = 2; k + 1)
      | let v: U64 if (let k: U64 = 3; v == k) => v
      else 0
      end

    // An assignment in a sub-expression is still seen after it.
    var late: U64
    let d = (let k: U64 = 5; late = k; k)

    // No parentheses around an if or while condition, a match operand or a
    // guard.
    var plain: U64 = 0
    if let k: U64 = 1; k == 1 then plain = plain + 1 end
    while let k: U64 = plain; k < 3 do plain = plain + 1 end
    match let k: U64 = plain; k
    | let v: U64 if let k: U64 = 4; v == k => plain = plain + 1
    end

    repeat plain = plain + 1 until (let k: U64 = plain; k > 4) end

    let cell = Cell
    cell(1) = (let k: U64 = 2; k)
    with w = (let k: Cell = cell; k) do plain = plain + w.read() end
    let partial = (let k: P = P; k)~add((let k: U64 = 2; k))
    let extra = P.default() + cell.double(3) + partial(3)

    let one = Counter(4)
    let two = Counter.other()

    if
      (t == 21) and (loops == 3) and (sum == 6) and (m == 3) and (late == 5)
        and (d == 5) and (one.first == 20) and (one.second == 21)
        and (one.third == 4) and (two.third == 7) and (plain == 8)
        and (extra == 16)
    then
      @pony_exitcode(1)
    end
