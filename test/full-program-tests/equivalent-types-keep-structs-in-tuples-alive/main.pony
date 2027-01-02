use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// The tuples in _held are boxed as ones with an S[Two], and the elements of the
// array have the type with an S[Three]. The type checker treats the two as the
// same, but each has its own descriptor. The garbage collector has to keep the
// structs and their strings alive. All strings have the same size, so that a new
// one reuses the memory of one that was collected.

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// ponyc can't compare Two and Three, because it takes too many steps. But
// Two is the same type as One, and so is Three.
interface val Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface val R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface val R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type One is Mid
type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]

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
  let _held: Array[((S[Three] ref, USize) | None)] =
    Array[((S[Three] ref, USize) | None)]
  var _last: ((S[Three] ref, USize) | None) = None

  new create(env: Env) =>
    let one: Any ref = Cell[One](0)
    var i: USize = 0
    while i < 200 do
      let cell: Any ref = Cell[Two](i)
      match cell
      | let c: Cell[Three] => _held.push(c.x); _last = c.x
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
      | (let g: S[Three] ref, let i: USize) =>
        if g.s == Text(i) then good = good + 1 end
      end
    end
    match _last
    | (let g: S[Three] ref, let i: USize) =>
      if g.s == Text(i) then good = good + 1 end
    end
    @pony_exitcode(if good == 201 then 1 else 2 end)
