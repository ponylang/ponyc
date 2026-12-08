use @pony_exitcode[None](code: I32)

actor Main
  new create(env: Env) =>
    // The break leaves the loop through the then clause, which assigns y.
    let c = env.args.size() > 0
    var y: String
    let r = while true do
      try
        if c then break USize(1) end
        y = "a"
        error
      then
        y = "t"
      end
      break USize(0)
    else
      y = "e"
      USize(0)
    end

    if (r == 1) and (y == "t") then
      @pony_exitcode(42)
    end
