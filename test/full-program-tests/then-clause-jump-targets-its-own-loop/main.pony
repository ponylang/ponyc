use @pony_exitcode[None](code: I32)

class R
  var thens: I32 = 0
  var afters: I32 = 0
  var fells: I32 = 0
  var inner_thens: I32 = 0

  fun ref f(n: USize) =>
    var outer: USize = 0
    while outer < 3 do
      outer = outer + 1
      try
        while true do
          if n < 100 then return end
        end
      then
        thens = thens + 1
        // This break targets the outer loop and replaces the return.
        if outer < 100 then break end
      end
      afters = afters + 1
    end
    fells = fells + 1

  fun ref g(n: USize) =>
    var outer: USize = 0
    while outer < 2 do
      outer = outer + 1
      var inner: USize = 0
      try
        while inner < 3 do
          inner = inner + 1
          if n < 100 then return end
        end
      then
        thens = thens + 10
        // This continue targets the outer loop and replaces the return.
        if outer < 100 then continue end
      end
      afters = afters + 100
    end
    fells = fells + 1

  // A break with a value in each crossed then clause takes the place of the
  // jump before it, and gives the outer loop its value.
  fun ref h(n: USize): I32 =>
    let r: I32 =
      while true do
        try
          try
            while true do
              if n < 100 then return 1 end
            end
          then
            inner_thens = inner_thens + 1
            if n < 50 then break I32(6) end
          end
        then
          if n < 10 then break I32(7) end
        end
        I32(0)
      else
        I32(0)
      end
    r

actor Main
  new create(env: Env) =>
    let r: R ref = R
    r.f(0)
    r.g(0)
    // h(5) is 7, h(20) is 6 and h(60) is 1, and each runs the inner then
    // clause once.
    let hs = r.h(5) + r.h(20) + r.h(60)
    @pony_exitcode(r.thens + r.afters + r.fells + hs + (r.inner_thens * 20))
