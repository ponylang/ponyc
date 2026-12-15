// Each loop has no else clause, and a continue or a break without a value
// runs the else None the compiler writes for it, so each loop gives None.
primitive P
  fun continue_in_body(): (U32 | None) =>
    var first = true
    repeat
      if first then
        first = false
        continue
      end
      U32(1)
    until true end

  fun continue_in_condition(): (U32 | None) =>
    var first = true
    repeat
      U32(1)
    until
      if first then
        first = false
        continue
      end
      true
    end

  fun break_in_body(): (U32 | None) =>
    repeat
      if true then break end
      U32(1)
    until true end

  fun break_in_condition(): (U32 | None) =>
    repeat
      U32(1)
    until
      if true then break end
      true
    end

  fun break_in_nested_else(): (U32 | None) =>
    repeat
      while false do None else break end
      U32(1)
    until true end

  fun break_in_lambda_capture(): (U32 | None) =>
    repeat
      let f = {()(x: U32 = (if true then break end; U32(2))): U32 => x}
      f()
    until true end

  fun continue_in_then(): (U32 | None) =>
    var first = true
    repeat
      try
        if first then error end
        U32(1)
      else
        U32(3)
      then
        if first then
          first = false
          continue
        end
      end
    until true end

  fun break_in_object_field(): (U32 | None) =>
    repeat
      let o = object
        let x: U32 = (if true then break end; U32(2))
      end
      o.x
    until true end

actor Main
  new create(env: Env) =>
    let results: Array[(U32 | None)] val = [
      P.continue_in_body()
      P.continue_in_condition()
      P.break_in_body()
      P.break_in_condition()
      P.break_in_nested_else()
      P.break_in_lambda_capture()
      P.continue_in_then()
      P.break_in_object_field()
    ]

    var nones: USize = 0
    for r in results.values() do
      if r is None then nones = nones + 1 end
    end

    if nones == results.size() then
      env.exitcode(1)
    else
      env.err.print("nones: " + nones.string())
    end
