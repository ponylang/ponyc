use @pony_exitcode[None](code: I32)

// An actor literal's field initialisers run in the actor's constructors. They
// read earlier fields, outer variables that the literal captures, and `this`,
// which is the new actor. Each check sets one bit of the exit code.

class Cell
  var n: U64 = 0
  new create() => None

actor Main
  new create(env: Env) =>
    let k: U64 = 10
    var count: U64 = 0
    let a = object
      embed c: Cell = Cell
      let s: String ref = String .> append("ab")
      // `k` is a later field, so these two read the outer `k`.
      let j: U64 = k + 1
      let f: {(): U64} val = {()(k): U64 => k}
      let k: U64 = j + s.size().u64()
      // `k` is an earlier field here.
      let m: U64 = k + 1
      let me: Any tag = this
      let loc_method: String = __loc.method_name()
      // The assignment changes the actor's copy of `count`.
      let n: U64 = (count = 5; count)

      be check(outer_count: U64) =>
        c.n = 1
        var code: I32 = 0
        if (c.n == 1) and (s.size() == 2) then code = code or 1 end
        if j == 11 then code = code or 2 end
        if f() == 10 then code = code or 4 end
        if k == 13 then code = code or 8 end
        if m == 14 then code = code or 16 end
        if (me is this) and (loc_method == "create") then code = code or 32 end
        if (n == 5) and (outer_count == 0) then code = code or 64 end
        @pony_exitcode(code)
    end
    a.check(count)
