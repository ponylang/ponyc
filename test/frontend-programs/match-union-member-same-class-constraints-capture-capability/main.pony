// A and B can both be Wrap[U8], so the pattern can match the operand's first
// member too. That member is val, and the capture is ref, so the match would
// have to tell the members apart by capability.
class Wrap[W]
class Box[T]

primitive P
  fun f[X: Any val, Y: Any val, A: Wrap[X], B: Wrap[Y]](
    x: (Box[A] val | Box[B] ref))
    : String
  =>
    match x
    | let y: Box[B] ref => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8, Wrap[U8], Wrap[U8]](Box[Wrap[U8]]))
