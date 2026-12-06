use @pony_exitcode[None](code: I32)

primitive Bad
  fun apply() ? => error

class D
  let _log: Array[String] ref
  new create(log: Array[String] ref) => _log = log
  fun ref dispose() => _log.push("dispose")

class Runner
  let log: Array[String] = Array[String]

  fun ref trace(): String =>
    let s = recover trn String end
    for x in log.values() do s.append(x); s.append(" ") end
    log.clear()
    consume s

  // An error in a then clause goes to the enclosing try, and the then clause
  // doesn't run again.
  fun ref error_in_then() =>
    try
      try
        log.push("body")
        if log.size() > 100 then error end
      else
        log.push("else")
      then
        log.push("then")
        Bad()?
      end
    else
      log.push("outer")
    end

  // A partial call in an else clause runs the then clause.
  fun ref partial_call_in_else() =>
    try
      try error else Bad()? then log.push("then") end
    else
      log.push("outer")
    end

  // An error that leaves two trys through their else clauses runs both then
  // clauses.
  fun ref error_through_nested_else() =>
    try
      try
        error
      else
        try error else error then log.push("inner") end
      then
        log.push("outer")
      end
    end

  // An error in a with body calls dispose once.
  fun ref error_in_with() =>
    try
      with d = D(log) do error end
    end

  // An error in a then clause run by a return goes to the enclosing try.
  fun ref error_in_then_on_return(): String =>
    try
      try
        if log.size() > 100 then error end
        return "returned"
      then
        log.push("then")
        Bad()?
      end
    else
      log.push("outer")
    end
    "fell through"

  // A return from a try in an else clause that can't error runs the outer then
  // clause once, and an error in it goes to the outermost try.
  fun ref error_in_outer_then_on_nested_return(): String =>
    try
      try
        error
      else
        try
          if log.size() > 100 then error end
          return "returned"
        else
          log.push("inner else")
        then
          log.push("inner then")
        end
      then
        log.push("outer then")
        Bad()?
      end
    else
      log.push("outermost")
    end
    "fell through"

  // A continue that leaves a try runs the then clause once, and an error in it
  // goes to the enclosing try.
  fun ref error_in_then_on_continue() =>
    var i: USize = 0
    try
      while i < 2 do
        i = i + 1
        try
          if log.size() > 100 then error end
          continue
        then
          log.push("then")
          if i == 2 then Bad()? end
        end
      end
    else
      log.push("outer")
    end

  // An error in the then clause of a partial function's try leaves the
  // function.
  fun ref partial_error_in_then() ? =>
    try
      log.push("body")
      if log.size() > 100 then error end
    then
      log.push("then")
      Bad()?
    end

  // An error in an else clause runs the then clause, and an error in that then
  // clause goes to the enclosing try.
  fun ref error_from_else_then_then() =>
    try
      try error else error then log.push("then"); Bad()? end
    else
      log.push("outer")
    end

  // An error in an inner with body calls each dispose once.
  fun ref error_in_nested_with() =>
    try
      with a = D(log) do
        with b = D(log) do error end
      end
    end

  // A return from an else clause that can error runs the then clause once, and
  // an error in it goes to the enclosing try.
  fun ref error_in_then_on_return_from_else(c: Bool): String =>
    try
      try
        error
      else
        if c then error end
        return "returned"
      then
        log.push("then")
        Bad()?
      end
    else
      log.push("outer")
    end
    "fell through"

  // A break that leaves a with block calls dispose once.
  fun ref break_from_with() =>
    while true do
      with d = D(log) do break end
    end

actor Main
  new create(env: Env) =>
    let r = Runner
    // The exit code is the number of the first case that fails, or 0.
    var failed: I32 = 0

    r.error_in_then()
    if (failed == 0) and (r.trace() != "body then outer ") then failed = 1 end

    r.partial_call_in_else()
    if (failed == 0) and (r.trace() != "then outer ") then failed = 2 end

    r.error_through_nested_else()
    if (failed == 0) and (r.trace() != "inner outer ") then failed = 3 end

    r.error_in_with()
    if (failed == 0) and (r.trace() != "dispose ") then failed = 4 end

    let v = r.error_in_then_on_return()
    if (failed == 0) and
      ((r.trace() != "then outer ") or (v != "fell through"))
    then
      failed = 5
    end

    r.break_from_with()
    if (failed == 0) and (r.trace() != "dispose ") then failed = 6 end

    r.error_in_then_on_continue()
    if (failed == 0) and (r.trace() != "then then outer ") then failed = 7 end

    try r.partial_error_in_then()? end
    if (failed == 0) and (r.trace() != "body then ") then failed = 8 end

    r.error_from_else_then_then()
    if (failed == 0) and (r.trace() != "then outer ") then failed = 9 end

    r.error_in_nested_with()
    if (failed == 0) and (r.trace() != "dispose dispose ") then failed = 10 end

    let w = r.error_in_outer_then_on_nested_return()
    if (failed == 0) and
      ((r.trace() != "inner then outer then outermost ")
        or (w != "fell through"))
    then
      failed = 11
    end

    let x = r.error_in_then_on_return_from_else(false)
    if (failed == 0) and
      ((r.trace() != "then outer ") or (x != "fell through"))
    then
      failed = 12
    end

    @pony_exitcode(failed)
