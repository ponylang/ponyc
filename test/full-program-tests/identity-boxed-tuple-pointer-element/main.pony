use @pony_exitcode[None](code: I32)

struct S
  var a: U8 = 0

struct G[A]
  var a: U8 = 0

class C

type _Id[X] is X

type _U is
  ( ((Pointer[U32] tag, U8), U8)
  | ((Pointer[String] tag, U8), U8)
  | None )

type _V is ((S tag, U8) | (C tag, U8))

actor Main
  new create(env: Env) =>
    // Structs and classes at the same and at different addresses.
    let s: S tag = S
    let s': S tag = S
    let c: C tag = C
    let bs: _V = (s, 1)
    let bs': _V = (s', 1)
    let bc: _V = (c, 1)

    if ((s, U8(1)) isnt bs) or (bs isnt (s, U8(1))) then return end
    if ((c, U8(1)) isnt bc) or (bc isnt (c, U8(1))) then return end
    if (bs is bs') or (bs' is bs) or (bs is bc) or (bc is bs) then return end

    // Equivalent types are the same type.
    let g: G[(None | String)] tag = G[(None | String)]
    let g': G[(String | None)] tag = g
    let bg: ((G[(None | String)] tag, U8) | None) = (g, 1)
    let bg': ((G[(String | None)] tag, U8) | None) = (g', 1)

    if ((g', U8(1)) isnt (g, U8(1))) or ((g', U8(1)) isnt bg) then return end
    if (bg' isnt bg) or (bg isnt bg') then return end

    // The same pointer, with types that are written with different aliases.
    let m: Pointer[U32] tag = Pointer[U32]
    let n: Pointer[String] tag = Pointer[String]
    let tm: (_Id[(Pointer[_Id[U32]] tag, U8)], U8) = ((m, 1), 1)
    let tn: (_Id[(Pointer[_Id[String]] tag, U8)], U8) = ((n, 1), 1)
    let am: _U = tm
    let an: _U = tn
    let bm: _U = ((m, U8(1)), U8(1))
    let bn: _U = ((n, U8(1)), U8(1))

    if (tm isnt am) or (tn isnt an) then return end
    if (am isnt bm) or (an isnt bn) then return end

    @pony_exitcode(1)
