use @memcmp[I32](a: Pointer[None] tag, b: Pointer[None] tag, n: USize)

trait C01Counted
  fun ref has_next(): Bool => false
  fun ref next(): (U64 | None) ? => error
  fun ref reset(): None => None

  fun ref total(): U64 =>
    var t: U64 = 0
    for x in this do
      match x | let n: U64 => t = t + n end
    end
    t

  fun ref total_after_reset(): U64 =>
    var t: U64 = 0
    for x in this.>reset() do
      match x | let n: U64 => t = t + n end
    end
    t

  fun ref nested(): U64 =>
    var t: U64 = 0
    for x in (reset(); this) do
      match x | let n: U64 => t = t + (n * 100) end
      for y in this do
        match y | let n: U64 => t = t + n end
      end
    end
    t + 4

  fun ref in_local(): U64 =>
    let i = this.>reset()
    var t: U64 = 0
    while i.has_next() do
      try match i.next()? | let n: U64 => t = t + n end end
    end
    t

  fun ref pairs(other: C01Counted ref): U64 =>
    var t: U64 = 0
    for (x, y) in (this.>reset(), other.>reset()) do
      match (x, y) | (let a: U64, let b: U64) => t = t + (a * b) end
    end
    t

class C01Narrow is C01Counted
  var _i: U64 = 0
  fun ref reset(): None => _i = 0
  fun ref has_next(): Bool => _i < 4
  fun ref next(): U64 => _i = _i + 1; _i

class C01Generic[A: (Integer[A] val & U64)] is C01Counted
  var _i: U64 = 0
  fun ref reset(): None => _i = 0
  fun ref has_next(): Bool => _i < 3
  fun ref next(): A ? =>
    _i = _i + 1
    if _i > 9 then error end
    A.from[U64](_i)

trait C01SubCounted is C01Counted
  fun ref next(): (U64 | None) => 9

class C01Sub is C01SubCounted
  var _i: U64 = 0
  fun ref has_next(): Bool => _i < 2
  fun ref next(): U64 => _i = _i + 1; _i

actor C01LoopActor is C01Counted
  var _i: U64 = 0
  fun ref has_next(): Bool => _i < 2
  fun ref next(): U64 => _i = _i + 1; _i + 1

  be run(env: Env) =>
    let n: C01Narrow ref = C01Narrow
    let g: C01Generic[U64] ref = C01Generic[U64]
    let s: C01Sub ref = C01Sub
    env.out.print(
      "codegen-for-loop-over-this: " +
      " ".join([
        n.total(); n.total_after_reset(); n.nested(); n.in_local()
        g.total(); s.total(); total(); n.pairs(g)
      ].values()))
    C07Act.ping(env.out)

class C02Foo

trait C02T
  fun v(): (C02Foo val | None)
  fun w(): String => match v() | let x: C02Foo val => "foo" else "else" end
  fun a(): String => try v() as C02Foo val; "foo" else "error raised" end

class C02C is C02T
  fun v(): C02Foo val => recover C02Foo end

trait C03T
  fun v(): (U64 | None)
  fun w(): U64 => match v() | let x: U64 => x else 0 end
  fun u(): String =>
    match v()
    | None => "none"
    | let x: U64 if x > 5 => "big"
    | let y: (U64 | None) => "union " + (try y as U64 else 0 end).string()
    end
  fun s(): String => match (v()) | let x: U64 => x.string() else "e" end

class C03C is C03T
  var n: U64 = 1
  fun v(): U64 => n

class C03N is C03T
  fun v(): None => None

class C03D is C03T
  fun v(): (U64 | None) => 9

trait C04T
  fun v(): (U64 | None)
  fun w(): U64 => match v() | let x: U64 => x else 0 end
  fun e(): U64 => match v() | None => 0 | let x: U64 => x end
  fun a(): U64 => try v() as U64 else 0 end

class C04C is C04T
  var n: U64 = 7
  fun v(): U64 => n

trait C05T
  fun ref get(): (U64 | None)
  fun ref run(n: U64): U64 =>
    var s: U64 = 0
    var i: U64 = 0
    while i < n do
      match get()
      | let x: U64 => s = s + x
      end
      i = i + 1
    end
    s

class C05C is C05T
  var _v: U64 = 0
  fun ref get(): U64 =>
    _v = (_v * 6364136223846793005) + 1442695040888963407
    _v >> 33

class C06D
  let n: U8

  new create(n': U8 = 0) =>
    n = n'

  fun eq(that: C06D box = match C06D(1) | C06D(2) => C06D(5) else C06D(6) end)
    : Bool
  =>
    that.n == 6

primitive C06P
  fun @f(x: I32 = @memcmp(addressof C06P.f, addressof C06P.f, 0)): I32 =>
    x + 1
