// Each check applies a method partially, calls the result, and returns whether
// the method got the right argument or gave the right result. Main sets one bit
// of the exit code for each group of checks that all pass.

class V

class C
  let _v: V

  new create(v: V) => _v = v
  fun box same(x: this->V ref): Bool => x is _v
  fun box both(x: this->V ref, y: V box): Bool => (x is _v) and (y is _v)
  fun box part(x: (this->V ref | None)): Bool => x is _v
  fun box diff(x: this->V ref, y: V box): Bool => (x is _v) and (y isnt _v)
  fun box get(): this->V ref => _v

class E
  let _c: C
  let _v: V

  new create(v: V) =>
    _c = C(v)
    _v = v

  fun box bound(): Bool => (_c~same(_v))()
  fun box unbound(): Bool => (_c~same())(_v)
  fun box result(): Bool => (_c~get())() is _v

primitive G
  fun bang[X](x: X!): X! => x
  fun list[X](x: Array[X!] box): USize => x.size()
  fun opt[X](x: (X | None)): Bool => x is None
  fun wide[X](x: (((X | U8), U8) | None)): U8 =>
    match x
    | (let n: U8, let m: U8) => n + m
    | (let n: Any tag, let m: U8) => 50 + m
    else
      0
    end
  fun pair[X](x: (((X | None), U8) | None)): U8 =>
    match x
    | (None, let n: U8) => n
    else
      0
    end

interface Maker
  new ref make()

class M
  let made: U8

  new ref make() => made = 7

interface First
  fun box second(x: U8, y: U8 = 7): U8

interface Second
  fun box second(x: U8, y: U8 = 9): U8

class Pair
  fun box second(x: U8, y: U8 = 3): U8 => y

primitive P
  fun call(f: {box (): Bool} box): Bool => f()

  fun correlated(c: C, v: V): Bool => call(c~same(v))
  fun two(c: C, v: V): Bool => call(c~both(v, v))
  fun named(c: C, v: V): Bool => call(c~both(where y = v, x = v))
  fun order(c: C, v: V, w: V): Bool => call(c~diff(where y = w, x = v))
  fun union(c: C, v: V): Bool => call(c~part(v))
  fun of_val(c: C val, v: V val): Bool => call(c~same(v))
  fun of_type_param[X: C ref](c: X, v: V): Bool => call(c~same(v))

  fun narrowed[X](x: X!, y: Array[X!] box): Bool =>
    iftype X <: Any #share then
      ((G~bang[X](x))() is x) and ((G~list[X](y))() == 1)
    else
      false
    end

  fun literal[X: Any val](): Bool =>
    iftype X <: String then
      let f = G~wide[X](("a", 1))
      f() == 51
    else
      false
    end

  // The call runs the default argument of Pair. The lambda still has a copy of
  // First's (ponylang/ponyc#4088).
  fun default[X: First ref](x: X): Bool =>
    iftype X <: Second ref then
      ((x~second(1))() == 7) and (x.second(1) == 3)
    else
      false
    end

  fun none[X](): Bool =>
    iftype X <: String val then
      (G~opt[X](None))() and ((G~pair[X]((None, 5)))() == 5)
    else
      false
    end

  fun maker[X: Maker ref](x: X): Bool =>
    iftype X <: M ref then (x~make())().made == 7 else false end

actor Main
  new create(env: Env) =>
    let v: V = V
    let c: C = C(v)
    let e: E = E(v)
    let w: V val = recover V end
    let d: C val = recover C(V) end
    var bits: I32 = 0
    if P.correlated(c, v) and not P.correlated(c, V) then bits = bits + 1 end
    if P.two(c, v) and P.named(c, v) and P.order(c, v, V) and
      not P.order(c, V, v)
    then
      bits = bits + 2
    end
    if P.union(c, v) and P.of_val(d, d.get()) and not P.of_val(d, w) then
      bits = bits + 4
    end
    if P.of_type_param[C](c, v) then bits = bits + 8 end
    if e.bound() and e.unbound() and e.result() then bits = bits + 16 end
    if P.narrowed[String val]("a", ["b"]) and P.none[String val]() and
      P.literal[String]() and P.maker[M](M.make()) and P.default[Pair](Pair)
    then
      bits = bits + 32
    end
    env.exitcode(bits)
