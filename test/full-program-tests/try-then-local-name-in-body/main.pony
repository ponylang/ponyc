// The try body and the else clause each declare a local named t, and the then
// clause declares its own t of another type. The then clause runs on every
// way out of the try, including a return in the body and an error in the
// else clause, and its t must be its own. The program exits with the number
// of values that come out wrong.
actor Main
  var _wrong: I32 = 0
  var _then: U64 = 0

  new create(env: Env) =>
    check(returns(), 4)
    check(_then, 5)
    try
      errors()?
      _wrong = _wrong + 1
    end
    check(_then, 13)
    env.exitcode(_wrong)

  fun ref returns(): U64 =>
    try
      let t: String = "body"
      if t.size() > 0 then return t.size().u64() end
      error
    else
      U64(1)
    then
      let t: (U64, U64, U64, U64) = (1, 2, 3, 4)
      _then = t._1 + t._4
    end

  fun ref errors(): U64 ? =>
    try
      error
    else
      let t: String = "else"
      if t.size() > 0 then error end
      U64(9)
    then
      let t: (U64, U64, U64, U64) = (5, 6, 7, 8)
      _then = t._1 + t._4
    end

  fun ref check(got: U64, expected: U64) =>
    if got != expected then _wrong = _wrong + 1 end
