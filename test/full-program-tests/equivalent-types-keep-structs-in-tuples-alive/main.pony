use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The tuples in _held are boxed as ones with an S[Three], and the elements of
// the array have the type with an S[Four]. They are one type, because the
// compiler can compare One with each, but each has its own descriptor. The
// garbage collector has to keep the structs and their strings alive. All
// strings have the same size, so that a new one reuses the memory of one that
// was collected.

class val A
class val Box[T]

type One is (A | Box[One])
type Three is (A | Box[(A | Box[(A | Box[Three])])])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])

primitive Text
  fun apply(n: USize): String ref^ =>
    let digits: String val = n.string()
    let s = String(40)
    s.append(digits)
    while s.size() < 40 do s.push('.') end
    s

struct S[X]
  var s: String ref
  new create(n: USize) => s = Text(n)

class Cell[X]
  let x: ((S[X] ref, USize) | None)

  new create(n: USize) =>
    let t: (S[X] ref, USize) = (S[X](n), n)
    x = t

actor Main
  let _held: Array[((S[Four] ref, USize) | None)] =
    Array[((S[Four] ref, USize) | None)]
  var _last: ((S[Four] ref, USize) | None) = None

  new create(env: Env) =>
    let one: Any ref = Cell[One](0)
    var i: USize = 0
    while i < 200 do
      let cell: Any ref = Cell[Three](i)
      match cell
      | let c: Cell[Four] => _held.push(c.x); _last = c.x
      end
      if one is cell then _held.clear() end
      i = i + 1
    end
    churn(20)

  be churn(n: USize) =>
    @pony_triggergc(@pony_ctx())
    var i: USize = 0
    while i < 2000 do Text(999); i = i + 1 end
    if n > 0 then churn(n - 1) else check() end

  be check() =>
    var good: USize = 0
    for h in _held.values() do
      match h
      | (let g: S[Four] ref, let i: USize) =>
        if g.s == Text(i) then good = good + 1 end
      end
    end
    match _last
    | (let g: S[Four] ref, let i: USize) =>
      if g.s == Text(i) then good = good + 1 end
    end
    @pony_exitcode(if good == 201 then 1 else 2 end)
