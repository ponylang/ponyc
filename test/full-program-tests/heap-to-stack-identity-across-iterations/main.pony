class Foo

class Holder
  var prev: (Foo | None) = None

primitive Callee
  // These aren't inlined, so the loop that calls them has only their results.
  fun \noinline\ digest(f: Foo box): USize =>
    digestof f

  fun \noinline\ is_same(f: Foo box, digest': USize): Bool =>
    (digestof f) == digest'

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

    env.exitcode(same + digests_in_callee())

  fun digests_in_callee(): I32 =>
    """
    How often a new Foo has the digest of the one before it. The loop allocates
    too little to start a collection, so on the heap each Foo has its own
    address.
    """
    var same: I32 = 0
    var prev: USize = 0
    var i: USize = 0
    while i < 10 do
      let f: Foo ref = Foo
      if Callee.is_same(f, prev) then same = same + 1 end
      prev = Callee.digest(f)
      i = i + 1
    end
    same
