use @pony_exitcode[None](code: I32)

primitive Q
  fun v(fail: Bool): I32 ? => if fail then error end; 7

primitive P
  fun f(
    a: I32 = try Q.v(true)? else -1 end,
    b: I32 = try Q.v(false)? else -1 end)
    : I32
  =>
    a + b

actor Main
  new create(env: Env) =>
    let g = P~f()
    let h = P~f(1)

    if (g() == 6) and (h() == 8) and (P.f() == 6) then
      @pony_exitcode(1)
    end
