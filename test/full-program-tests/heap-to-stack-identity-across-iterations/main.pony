class Foo

class Holder
  var prev: (Foo | None) = None

actor Main
  new create(env: Env) =>
    // Each new Foo must differ from the one the previous iteration stored.
    let h: Holder ref = Holder
    var same: I32 = 0
    var i: USize = 0
    while i < 10 do
      let f: Foo ref = Foo
      if f is h.prev then same = same + 1 end
      h.prev = f
      i = i + 1
    end
    env.exitcode(same)
