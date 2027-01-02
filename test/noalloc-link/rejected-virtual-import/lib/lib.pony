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
  fun put(n: U64): U64 =>
    let object' = Object(n)
    Keep.store(Kept, object', false)
    object'.n

primitive Forward
  fun apply(p: Put, n: U64): U64 => p.put(n)

trait val Twice
  fun twice(n: U64): U64

primitive Twice1 is Twice
  fun twice(n: U64): U64 => 1
primitive Twice2 is Twice
  fun twice(n: U64): U64 => 2
primitive Twice3 is Twice
  fun twice(n: U64): U64 => 3
primitive Twice4 is Twice
  fun twice(n: U64): U64 => 4

class val PutTwice is Twice
  let _put: Put
  new val create(put: Put) => _put = put
  fun twice(n: U64): U64 => _put.put(n) + _put.put(n + 1)

primitive Digits
  fun apply(s: Stringable val, n: U64): USize => s.string().size()

// LLVM can make one function of New.make and the two methods that are equal to
// it. The names of those two don't show that a virtual call can run them.
trait val Make
  fun make(old: Object, n: U64): Object

primitive Before
  fun \noinline\ other(old: Object, n: U64): Object => Object(n + 1)
primitive New is Make
  fun \noinline\ make(old: Object, n: U64): Object => Object(n + 1)
primitive After
  fun \noinline\ other(old: Object, n: U64): Object => Object(n + 1)

primitive Make1 is Make
  fun make(old: Object, n: U64): Object => old
primitive Make2 is Make
  fun make(old: Object, n: U64): Object => old .> add(n)
primitive Make3 is Make
  fun make(old: Object, n: U64): Object => old .> add(n + 3)
primitive Make4 is Make
  fun make(old: Object, n: U64): Object => old .> add(n + 4)

class Object
  var n: U64
  new create(n': U64) => n = n'
  fun ref add(x: U64) => n = n + x

class Kept
  var object': (Object | None) = None
  new create() => None

primitive Keep
  // LTO doesn't inline this one, but it can make a copy for `keep` = false.
  fun \noinline\ @store(kept: Kept, object': Object, keep: Bool) =>
    object'.n = object'.n + 1
    if keep then kept.object' = object' end

// Another caller, which isn't \noalloc\.
actor KeepOne
  let _kept: Kept = Kept
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be run() =>
    KeepAlways(_kept)
    _out.print(
      match _kept.object'
      | let o: Object => o.n.string()
      else "none"
      end)

primitive KeepAlways
  fun \noinline\ apply(kept: Kept) => Keep.store(kept, Object(3), true)

trait val Nested
  fun run(o: Object): U64

primitive Nested1 is Nested
  fun run(o: Object): U64 => o.n + 1
primitive Nested2 is Nested
  fun run(o: Object): U64 => o.n + 2
primitive Nested3 is Nested
  fun run(o: Object): U64 => o.n + 3
primitive Nested4 is Nested
  fun run(o: Object): U64 => o.n + 4
primitive Nested5 is Nested
  fun run(o: Object): U64 => Object(o.n + 5).n

primitive Nest
  fun \noalloc\ apply(m: Nested, o: Object): U64 => _run(m, o)

  fun _run(m: Nested, o: Object): U64 => m.run(o)

trait val Nests
  fun nest(n: U64): U64

primitive Nests1 is Nests
  fun nest(n: U64): U64 => 1
primitive Nests2 is Nests
  fun nest(n: U64): U64 => 2
primitive Nests3 is Nests
  fun nest(n: U64): U64 => 3
primitive Nests4 is Nests
  fun nest(n: U64): U64 => 4
primitive Nests5 is Nests
  fun nest(n: U64): U64 =>
    let m: Nested =
      match n
      | 1 => Nested1
      | 2 => Nested2
      | 3 => Nested3
      | 4 => Nested4
      else Nested5
      end
    Nest(m, Object(n))

trait val Allocates
  fun go(n: U64): U64

primitive Allocates1 is Allocates
  fun go(n: U64): U64 => 1
primitive Allocates2 is Allocates
  fun go(n: U64): U64 => 2
primitive Allocates3 is Allocates
  fun go(n: U64): U64 => 3
primitive Allocates4 is Allocates
  fun go(n: U64): U64 => 4
primitive Allocates5 is Allocates
  fun go(n: U64): U64 =>
    Nest(Nested1, Object(n)) + Array[U64](n.usize()).size().u64()

// Keeps an array on the heap, so the linker can't remove it.
primitive KeepArray
  fun \noinline\ apply(a: Array[U64]): U64 =>
    let list = Array[Array[U64]]
    list.push(a)
    list.size().u64()

// A cyclic virtual target that allocates must be rejected.
trait val CycleAlloc
  fun go(n: U64): U64

primitive CycleAllocStart
  fun \noalloc\ apply(c: CycleAlloc, n: U64): U64 => _start(c, n)

  fun _start(c: CycleAlloc, n: U64): U64 => c.go(n)

primitive CycleAlloc1 is CycleAlloc
  fun go(n: U64): U64 => 1

primitive CycleAlloc2 is CycleAlloc
  fun go(n: U64): U64 => 2

primitive CycleAlloc3 is CycleAlloc
  fun go(n: U64): U64 => 3

primitive CycleAlloc4 is CycleAlloc
  fun go(n: U64): U64 => 4

primitive CycleAlloc5 is CycleAlloc
  fun go(n: U64): U64 =>
    if n > 4 then CycleAllocStart(CycleAlloc5, n / 2)
    else Nest(Nested1, Object(n)) + KeepArray(Array[U64](n.usize() + 4))
    end
