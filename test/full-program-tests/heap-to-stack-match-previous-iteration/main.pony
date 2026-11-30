class Foo
  var x: USize = 0

class Holder
  var prev: (Foo | None) = None

actor Main
  new create(env: Env) =>
    // Each iteration must read the Foo that the previous iteration stored.
    let h: Holder ref = Holder
    var wrong: I32 = 0
    var i: USize = 0
    while i < 10 do
      let f: Foo ref = Foo
      f.x = i
      match h.prev
      | let p: Foo => if p.x != (i - 1) then wrong = wrong + 1 end
      end
      h.prev = f
      i = i + 1
    end
    env.exitcode(wrong)
