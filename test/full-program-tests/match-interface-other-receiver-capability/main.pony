use @pony_exitcode[None](code: I32)

interface I
  fun f(): U8

// K.f needs a ref receiver, so a K isn't an I.
class K[A]
  fun ref f(): U8 => 1

class D
  fun f(): U8 => 2

actor Main
  new create(env: Env) =>
    let k: K[U8] tag = K[U8]
    if (value(k) != 0) or (value(recover val D end) != 2) then
      @pony_exitcode(1)
    end

  fun value(x: (I val | K[U8] tag | None)): U8 =>
    match x
    | let i: I val => i.f()
    else
      0
    end
