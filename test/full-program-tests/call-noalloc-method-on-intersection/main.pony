// A release build rejects a \noalloc\ method that can allocate. It must not
// reject this program.

use @printf[I32](fmt: Pointer[U8] tag, ...)

// The method of (Tuple & TupleOrNone) has the types of both members' methods.
trait Tuple
  fun \noalloc\ m(a: (U32, String)): U32

interface TupleOrNone
  fun m(a: (U32, (String | None))): U32

class Tuple1 is Tuple
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): U32 => a._1

class Tuple2 is Tuple
  new create() => None
  fun \noalloc\ m(a: (U32, (String | None | Main))): U32 => a._1 + 1

// The method that (WideOrNone & Wide) gives Wide1 takes the U64 out of a box.
// That doesn't allocate. With all of these types, the call goes through the
// vtable.
trait Wide
  fun \noalloc\ m(a: (U32, U64)): U32

interface WideOrNone
  fun m(a: (U32, (U64 | None))): U32

class Wide1 is Wide
  new create() => None
  fun \noalloc\ m(a: (U32, U64)): U32 => a._1

class Wide2[A] is Wide
  new create() => None
  fun \noalloc\ m(a: (U32, (U64 | None))): U32 => a._1 + 1

// Big doesn't implement Small, and its method for a call through SmallOrNone
// boxes the U128.
trait Small
  fun \noalloc\ @m(a: U32): (String | U128)

interface SmallOrNone
  fun @m(a: U32): (String | U128 | None)

class Small1 is Small
  new create() => None
  fun \noalloc\ @m(a: U32): String => "abc"

class Big
  new create() => None
  fun @m(a: U32): U128 => a.u128()

// Calls through Key and through KeyOrNone both box the U128 for Key1's method.
// With Key's types, the method doesn't keep the box, so the box can be on the
// stack. With KeyOrNone's types, the method can keep it, so the box is on the
// heap. No \noalloc\ method makes that call.
trait Key
  fun \noalloc\ ref m(a: U128, b: U32): U32

interface KeyOrNone
  fun ref m(a: U128, b: (U32 | None)): U32

class Key1 is Key
  var last: Any val = None
  new create() => None
  fun \noalloc\ ref m(a: Any val, b: (U32 | None)): U32 =>
    match b
    | let x: U32 => x
    | None => last = a; 0
    end

// Counter isn't a Nothing, but the compiler counts its method as a possible
// target of the call in Calls.nothing, because Nothing is an interface. The
// method that (Quiet & NothingOrNumber) gives Counter returns nothing, so it
// makes no box.
trait Quiet
  fun \noalloc\ @m(a: U32): None

interface NothingOrNumber
  fun @m(a: U32): (U128 | None)

interface Nothing
  fun @m(a: U32): None

class Quiet1 is Quiet
  new create() => None
  fun \noalloc\ @m(a: U32): None => None

class Quiet2 is Quiet
  new create() => None
  fun \noalloc\ @m(a: U32): None => None

class Counter
  new create() => None
  fun @m(a: U32): U128 => a.u128()

primitive Calls
  fun \noalloc\ tuple(x: (Tuple & TupleOrNone), n: U32): U32 => x.m((n, "a"))

  fun \noalloc\ wide_or_none(x: (WideOrNone & Wide), n: U32): U32 =>
    x.m((n, None))
  fun wide(x: Wide, n: U32): U32 => x.m((n, 1))

  fun small_or_none(x: SmallOrNone, n: U32): U32 => number(x.m(n))
  fun small(x: (Small & SmallOrNone), n: U32): U32 => number(x.m(n))

  fun number(x: (String | U128 | None)): U32 =>
    match x
    | let s: String => s.size().u32()
    | let n: U128 => n.u32()
    | None => 0
    end

  fun \noalloc\ quiet(x: Quiet, n: U32): U32 => nothing(x, n)
  fun nothing(x: Nothing, n: U32): U32 => x.m(n); n
  fun quiet_both(x: (Quiet & NothingOrNumber), n: U32): U32 => x.m(n); n
  fun nothing_or_number(x: NothingOrNumber, n: U32): U32 =>
    match x.m(n) | let y: U128 => y.u32() else 0 end

  fun \noalloc\ key(x: Key, n: U32): U32 => x.m(n.u128(), n)
  fun key_or_none(x: KeyOrNone, n: U32): U32 => x.m(n.u128(), None)

actor Main
  new create(env: Env) =>
    let n = U32(7)
    print("tuple", Calls.tuple(Tuple1, n), Calls.tuple(Tuple2, n))
    print("wide", Calls.wide(Wide1, n),
      Calls.wide_or_none(Wide2[U8], n) + Calls.wide_or_none(Wide2[U16], n)
        + Calls.wide_or_none(Wide2[U32], n) + Calls.wide_or_none(Wide2[U64], n)
        + Calls.wide_or_none(Wide2[Bool], n))
    print("small", Calls.small_or_none(Big, n), Calls.small(Small1, n))
    print("quiet", Calls.quiet(Quiet1, n), Calls.quiet_both(Quiet2, n))
    print("nothing",
      Calls.quiet(Quiet2, n), Calls.nothing_or_number(Counter, n))
    print("key", Calls.key(Key1, n), Calls.key_or_none(Key1, n))

  fun print(name: String, a: U32, b: U32) =>
    @printf("%s %u %u\n".cstring(), name.cstring(), a, b)
