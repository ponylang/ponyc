use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Cell[Two] can become a Cell[Three] through a Cell[One], because the type
// checker can compare One with Two and with Three. The tuple in the field is
// boxed as one with an S[Two], and the actor's field has the type with an
// S[Three]. The garbage collector has to keep the struct's string alive.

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

struct S[X]
  var s: String ref = String.>append("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")

class Cell[X]
  let x: ((S[X] ref, U32) | None)

  new create() =>
    let t: (S[X] ref, U32) = (S[X], 7)
    x = t

actor Main
  var _held: ((S[Three] ref, U32) | None) = None

  new create(env: Env) =>
    let one: Any ref = Cell[One]
    let cell: Any ref = Cell[Two]
    match cell
    | let c: Cell[Three] => _held = c.x
    end
    if one is cell then _held = None end
    churn(100)

  be churn(n: USize) =>
    @pony_triggergc(@pony_ctx())
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end
    if n > 0 then churn(n - 1) else check() end

  be check() =>
    match _held
    | (let g: S[Three] ref, _) =>
      @pony_exitcode(
        if g.s == "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" then 1 else 2 end)
    else
      @pony_exitcode(3)
    end
