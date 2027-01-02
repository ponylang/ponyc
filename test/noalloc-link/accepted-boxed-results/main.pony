// A class's method returns a value that needs a box to become the call's
// result. Each \noalloc\ method here only reads the result, so the box doesn't
// need the heap.
use "lib"

trait Parser
  fun \noalloc\ parse(a: U8): (U32, (String | None))
  fun \noalloc\ try_parse(a: U8): (U32, (String | None)) ?
  fun \noalloc\ wide(a: U8): (U128, (String | None))

class Named is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, String) => (1 + a.u32(), "named")

  fun \noalloc\ try_parse(a: U8): (U32, String) ? =>
    if a == 9 then error else (10, "named") end

  fun \noalloc\ wide(a: U8): (U128, String) => (1 << a.u128(), "named")

class Unnamed is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (2 + a.u32(), None)

  fun \noalloc\ try_parse(a: U8): (U32, None) ? =>
    if a == 9 then error else (20, None) end

  fun \noalloc\ wide(a: U8): (U128, None) => (3 << a.u128(), None)

class Numbered is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, None) => (3 + a.u32(), None)
  fun \noalloc\ try_parse(a: U8): (U32, None) => (30, None)
  fun \noalloc\ wide(a: U8): (U128, None) => (5 << a.u128(), None)

class Titled is Parser
  new create() => None
  fun \noalloc\ parse(a: U8): (U32, String) => (4 + a.u32(), "titled")
  fun \noalloc\ try_parse(a: U8): (U32, String) => (40, "titled")
  fun \noalloc\ wide(a: U8): (U128, String) => (7 << a.u128(), "titled")

class Cell
  var value: U64
  new create(value': U64) => value = value'

trait Counter
  fun \noalloc\ count(c: Cell): (Cell, (F64 | None))

class Measured is Counter
  new create() => None
  fun \noalloc\ count(c: Cell): (Cell, F64) => (c, 1.0)

class Counted is Counter
  new create() => None

  fun \noalloc\ count(c: Cell): (Cell, None) =>
    c.value = c.value + 1
    (c, None)

trait Scaled
  fun \noalloc\ scale(n: U64): U64

class Meters is (Source & Scaled)
  new create() => None
  fun \noalloc\ size(s: String box): U64 => s.size().u64()
  fun \noalloc\ scale(n: U64): U64 => n * 100

class Feet is (Source & Scaled)
  new create() => None
  fun \noalloc\ size(s: String box): U64 => s.size().u64() + 1
  fun \noalloc\ scale(n: U64): U64 => n * 30

type Two is (Named box | Unnamed box)
type Four is (Named box | Unnamed box | Numbered box | Titled box)

primitive Calls
  fun \noalloc, noinline\ size_or_zero(s: Source box, text: String): U64 =>
    match s.size(text)
    | let size: U64 => size
    | None => 0
    end

  fun \noalloc, noinline\ size_default_or_zero(s: SourceDefault box,
    text: String): U64 =>
    match s.size(text)
    | let size: U64 => size
    | None => 0
    end

  fun \noalloc, noinline\ count(c: Counter box, n: U64): U64 =>
    c.count(Cell(n))._1.value

  fun \noalloc, noinline\ scaled(p: (Source box & Scaled box)): U64 =>
    match p.size("ab")
    | let size: U64 => p.scale(size)
    | None => 0
    end

  fun \noalloc, noinline\ number[P: Parser box](p: P): U32 => p.parse(7)._1

  fun \noalloc, noinline\ name_size(p: Four): USize =>
    match p.parse(7)
    | (_, let s: String) => s.size()
    else
      0
    end

  fun \noalloc, noinline\ partial[P: Parser box](p: P, a: U8): U32 =>
    try p.try_parse(a)?._1 else 99 end

  fun \noalloc, noinline\ wide[P: Parser box](p: P): U64 =>
    (p.wide(70)._1 >> 64).u64()

  fun \noalloc, noinline\ in_loop[P: Parser box](p: P, n: U8): U32 =>
    var sum: U32 = 0
    var i: U8 = 0
    while i < n do
      sum = sum + p.parse(i)._1
      i = i + 1
    end
    sum

actor Main
  new create(env: Env) =>
    for s in [as Source box: Known; Unknown].values() do
      env.out.print(Calls.size_or_zero(s, "abc").string())
    end

    for s in [as SourceDefault box: KnownDefault; UnknownDefault].values() do
      env.out.print(Calls.size_default_or_zero(s, "abc").string())
    end

    for c in [as Counter box: Measured; Counted].values() do
      env.out.print(Calls.count(c, 4).string())
    end

    for p in [as (Source box & Scaled box): Meters; Feet].values() do
      env.out.print(Calls.scaled(p).string())
    end

    for p in [as Two: Named; Unnamed].values() do
      env.out.print(Calls.number[Two](p).string())
    end

    for p in [as Four: Named; Unnamed; Numbered; Titled].values() do
      env.out.print(" ".join([
        Calls.number[Four](p).string()
        Calls.name_size(p).string()
        Calls.partial[Four](p, 1).string()
        Calls.partial[Four](p, 9).string()
        Calls.wide[Four](p).string()
        Calls.in_loop[Four](p, 3).string()
      ].values()))
    end
