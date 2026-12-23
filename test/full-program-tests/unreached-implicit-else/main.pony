use @pony_exitcode[None](code: I32)

actor Main
  """
  The compiler adds an `else None` to a `repeat` or a `try ... then` without an
  `else`. It counts only when something can reach it. Some methods here have one
  that nothing reaches, and others have one that something does.
  """
  var _cleanups: U32 = 0

  new create(env: Env) =>
    let passed =
      (_repeat(true, true) == 1)
        and (_repeat(false, true) == 0)
        and (_repeat_break_in_condition(true, true) == 1)
        and (_repeat_break_in_condition(false, true) == 0)
        and (_repeat_break_after_try(true, true) == 1)
        and (_repeat_break_after_try(false, true) == 0)
        and (_repeat_continue(3) is None)
        and (_repeat_continue(1) is U8(1))
        and (_try_value(5) == 6)
        and (_try_return(5) == 7)
        and (_try_as(U8(4)) is U8(4))
        and (_try_as(None) is None)
        and (_try_caught(true) == 9)
        and (_try_error_in_else(true) is None)
        and (_try_error_in_else(false) is U8(2))
        and (_try_in_loop(3) == 3)
        and (_try_value_not_used() == 8)
        and (_try_error_in_dead_code(true) == 1)
        and (_try_error_in_dead_code(false) == 2)

    // Each `then` runs once for each time that control leaves its `try`.
    if passed and (_cleanups == 15) then
      @pony_exitcode(1)
    end

  fun _repeat(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match \exhaustive\ b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else true end
      end
    x

  fun _repeat_break_in_condition(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        match \exhaustive\ b
        | true => break U8(1)
        | false => return 0
        end
      until
        if c then continue else if b then break "no" else true end end
      end
    x

  fun ref _repeat_break_after_try(b: Bool, c: Bool): U8 =>
    let x: U8 =
      repeat
        try
          if b then break U8(1) else return 0 end
        then
          _cleanup()
        end
      until
        if c then continue else if b then break "no" else true end end
      end
    x

  fun _repeat_continue(n: U8): (U8 | None) =>
    repeat
      if n > 2 then continue end
      n
    until true end

  fun ref _try_value(n: U8): U8 =>
    let x: U8 = try n + 1 then _cleanup() end
    x

  fun ref _try_return(n: U8): U8 =>
    try return n + 2 then _cleanup() end

  fun ref _try_as(n: (U8 | None)): (U8 | None) =>
    try n as U8 then _cleanup() end

  fun ref _try_caught(b: Bool): U8 =>
    try
      try _fail(b)? else return 9 end
      return 8
    then
      _cleanup()
    end

  fun ref _try_error_in_else(b: Bool): (U8 | None) =>
    try
      try _fail(b)? else error end
      U8(2)
    then
      _cleanup()
    end

  fun ref _try_in_loop(n: U8): U8 =>
    var i: U8 = 0
    while i < n do
      try
        i = i + 1
        continue
      then
        _cleanup()
      end
    end
    i

  fun ref _try_value_not_used(): U8 =>
    var x: U8 = 0
    try x = 8 then _cleanup() end
    x

  fun ref _try_error_in_dead_code(b: Bool): U8 =>
    let x: U8 =
      try
        repeat
          if b then return 1 else break U8(2) end
        until
          _fail(true)?
          true
        end
      then
        _cleanup()
      end
    x

  fun ref _cleanup() =>
    _cleanups = _cleanups + 1

  fun _fail(b: Bool) ? =>
    if b then error end
