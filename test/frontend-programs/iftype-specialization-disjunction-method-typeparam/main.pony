use @pony_exitcode[None](code: I32)

primitive Checker
  fun check[A: Any val](a: A): U8 =>
    0

  fun check[A: Any val](a: A): U8 iftype A <: U32 val or A <: U8 val =>
    a.string().size().u8()

actor Main
  new create(env: Env) =>
    let r1 = Checker.check[U32](42)
    let r2 = Checker.check[U8](7)
    let r3 = Checker.check[None](None)
    if (r1 == 2) and (r2 == 1) and (r3 == 0) then
      @pony_exitcode(1)
    else
      @pony_exitcode(2)
    end
