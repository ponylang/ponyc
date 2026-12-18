use @pony_exitcode[None](code: I32)

// The field initialisers of an actor literal consume the outer `b` and declare
// locals called `b`. The local in the `if` branch isn't in scope at
// the `consume`, so the new actor gets the outer value. The `consume` in the
// `match` case is of the case's own local.

class Buf
  let v: U8
  new iso create(v': U8) => v = v'

actor Main
  new create(env: Env) =>
    let b: Buf iso = Buf(7)
    let a = object
      let got: U8 = (if true then let b: U8 = 1; b else 0 end) + (consume b).v
      let own: U8 =
        match (U8(2), U8(3))
        | (let k: U8, let b: U8) => k + (consume b)
        end

      be check() => @pony_exitcode((got.i32() * 10) + own.i32())
    end
    a.check()
