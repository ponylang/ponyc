use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Cell[Three] can become a Cell[Four] through a Cell[One], because the type
// checker can compare One with Three and with Four. The tuple in the field is
// boxed as one with an S[Three], and the actor's field has the type with an
// S[Four]. The garbage collector has to keep the struct's string alive.

class val A
class val Box[T]

type One is (A | Box[One])
type Three is (A | Box[(A | Box[(A | Box[Three])])])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])

struct S[X]
  var s: String ref = String.>append("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")

class Cell[X]
  let x: ((S[X] ref, U32) | None)

  new create() =>
    let t: (S[X] ref, U32) = (S[X], 7)
    x = t

actor Main
  var _held: ((S[Four] ref, U32) | None) = None

  new create(env: Env) =>
    let one: Any ref = Cell[One]
    let cell: Any ref = Cell[Three]
    match cell
    | let c: Cell[Four] => _held = c.x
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
    | (let g: S[Four] ref, _) =>
      @pony_exitcode(
        if g.s == "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" then 1 else 2 end)
    else
      @pony_exitcode(3)
    end
