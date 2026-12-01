class Foo
  var x: USize = 0

class Holder
  var prev: Foo = Foo

actor Main
  new create(env: Env) =>
    // Each iteration must read the Foo that the last storing iteration stored.
    // Only even iterations store.
    let h: Holder ref = Holder
    var expected: USize = 0
    var wrong: I32 = 0
    var i: USize = 0
    while i < 10 do
      if h.prev.x != expected then wrong = wrong + 1 end
      let f: Foo ref = Foo
      f.x = i + 1
      if (i % 2) == 0 then
        h.prev = f
        expected = i + 1
      end
      i = i + 1
    end
    env.exitcode(wrong)
