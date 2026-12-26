// Only a program with the FFI can call `advance` on Fixed, because a primitive
// has no `ref`. So it doesn't matter that Fixed.advance can run Stores.put.
interface val Put
  fun put(n: U64): U64

primitive Zero
  fun put(n: U64): U64 => 0

primitive One
  fun put(n: U64): U64 => 1

primitive Two
  fun put(n: U64): U64 => 2

primitive Three
  fun put(n: U64): U64 => 3

primitive Stores
  fun put(n: U64): U64 => Array[U64](n.usize()).space().u64()

primitive ForwardPut
  fun \noinline\ apply(p: Put, n: U64): U64 => p.put(n)

trait Stepper
  fun \noalloc\ ref advance(p: Put, n: U64): U64

primitive Fixed is Stepper
  fun \noalloc\ ref advance(p: Put, n: U64): U64 => ForwardPut(p, n)

class Counter is Stepper
  var _count: U64 = 0

  new create() => None

  fun \noalloc\ ref advance(p: Put, n: U64): U64 =>
    _count = _count + n
    _count

primitive Advance
  fun \noalloc\ apply(s: Stepper ref, p: Put, n: U64): U64 => s.advance(p, n)

primitive NeedsFFI
  fun apply(out: OutStream) =>
    var sum: U64 = 0

    for p in [as Put: Zero; One; Two; Three; Stores].values() do
      sum = sum + ForwardPut(p, 0)
    end

    let fixed: Any tag = Fixed
    out.print("fixed " + (digestof fixed is digestof fixed).string())
    out.print("step " + Advance(Counter, One, 2).string() + " " + sum.string())
