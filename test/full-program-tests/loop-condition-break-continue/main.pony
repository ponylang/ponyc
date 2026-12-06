use @pony_exitcode[None](code: I32)

actor Main
  new create(env: Env) =>
    var r: I32 = 0

    // A break in a top-level loop's condition leaves that loop.
    var n: USize = 0
    while (if n > 2 then break end; n = n + 1; true) do None end
    if n == 3 then r = r + 1 end

    // A continue in a condition starts the condition again, without the
    // body's value, so the else clause gives the loop's value.
    var m: USize = 0
    let s =
      while
        m = m + 1
        if m == 2 then continue end
        m == 1
      do
        "body"
      else
        "else"
      end
    if s == "else" then r = r + 2 end

    // A break with a value in an inner loop's condition gives that loop its
    // value, even when the body and the else clause can only error.
    try
      while true do
        let v =
          while (if true then break U64(42) end; true) do
            error
          else
            error
          end
        if v == 42 then r = r + 4 end
        break
      end
    end

    // A body's continue reaches a repeat's condition, whose break with a value
    // gives the loop that value.
    var k: USize = 0
    let w: USize =
      try
        repeat
          k = k + 1
          if k < 3 then continue end
          error
        until (if k > 0 then break USize(42) end; false) else error end
      else
        0
      end
    if w == 42 then r = r + 8 end

    @pony_exitcode(r)
