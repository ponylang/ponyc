class Foo
  var x: USize = 0

class Holder
  var prev: Foo = Foo

actor Main
  new create(env: Env) =>
    // Each iteration must read the Foo that the previous iteration stored.
    let h: Holder ref = Holder
    var wrong: I32 = 0
    var i: USize = 0
    while i < 10 do
      let f: Foo ref = Foo
      f.x = i + 1
      if h.prev.x != i then wrong = wrong + 1 end
      h.prev = f
      i = i + 1
    end
    env.exitcode(wrong)
