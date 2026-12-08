use @pony_exitcode[None](code: I32)

class D
  let _counter: Counter
  new create(counter: Counter) => _counter = counter
  fun ref dispose() => _counter.n = _counter.n + 8

class Counter
  var n: I32 = 0

primitive P
  fun fail() ? => error

actor Main
  new create(env: Env) =>
    let counter: Counter ref = Counter

    // A break in an inner loop's else clause runs the then clause between.
    while true do
      try
        while false do None else break end
      then
        counter.n = counter.n + 1
      end
    end

    // So does a continue.
    var i: USize = 0
    while i < 1 do
      i = i + 1
      try
        while false do None else continue end
      then
        counter.n = counter.n + 2
      end
    end

    // A break in a repeat loop's else clause, which runs when the last pass
    // ends with a continue.
    while true do
      try
        repeat continue until true else break end
      then
        counter.n = counter.n + 4
      end
    end

    // A break in an inner loop's else clause runs dispose between.
    while true do
      with d = D(counter) do
        while false do None else break end
      end
    end

    // A break with a value from an inner loop's else clause runs the then
    // clause and still gives the outer loop its value.
    let r: I32 =
      while true do
        try
          while false do None else break I32(32) end
        then
          counter.n = counter.n + 16
        end
        I32(0)
      else
        I32(0)
      end
    counter.n = counter.n + r

    // An error in a then clause that such a break runs goes to the else
    // clause of an outer try.
    try
      while true do
        try
          while false do None else break end
        then
          counter.n = counter.n + 64
          P.fail()?
        end
      end
    else
      counter.n = counter.n + 128
    end

    @pony_exitcode(counter.n)
