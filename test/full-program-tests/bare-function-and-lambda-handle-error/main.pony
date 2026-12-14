use @pony_exitcode[None](code: I32)

actor Main
  new create(env: Env) =>
    let lbd = @{(s: String): I32 => try s.u8()?.i32() else -1 end}

    if (foo("12") == 12) and (foo("x") == -1) and
      (lbd("12") == 12) and (lbd("x") == -1)
    then
      @pony_exitcode(1)
    end

  fun @foo(s: String): I32 =>
    try s.u8()?.i32() else -1 end
