// Generic code calls a method on a union. The call is checked against the
// constraint, and no member's method fits all the members, except that C.number
// fits when C is a member.
class A
  new create() => None
  fun plain(a: (U32 | None)): (U32 | None) => a
  fun tuple(a: ((U32 | None), U32)): (U32, (U32 | None)) => (a._2, a._1)
  fun generic[E: Any val](a: (E | None)): (E | None) => a
  fun \noalloc\ @bare(a: (U32 | None)): (U32 | None) => a

  fun maybe(a: (U32 | None)): U32 ? =>
    match a
    | let n: U32 if n < 10 => n
    else
      error
    end

  fun number(a: (U32 | U128)): U32 =>
    match a
    | let n: U32 => n
    else
      0
    end

class B
  new create() => None
  fun plain(a: (U32 | String)): (U32 | String) => a.string()
  fun tuple(a: (U32, (U32 | String))): (U32, (U32 | String)) => (a._1, "b")
  fun generic[E: Any val](a: (E | String)): (E | String) => "b"
  // A.bare is `\noalloc\`, and this one allocates.
  fun @bare(a: (U32 | String)): (U32 | String) => "b".clone()
  fun maybe(a: (U32 | String)): String => a.string()

  fun number(a: (U32 | U64)): U32 =>
    match a
    | let n: U32 => n
    else
      0
    end

class C
  new create() => None
  fun plain(a: U32): U32 => a + 1
  fun tuple(a: (U32, U32)): (U32, U32) => (a._1 + 1, a._2 + 1)
  fun generic[E: Any val](a: E): E => a
  fun @bare(a: U32): U32 => a + 1
  fun maybe(a: U32): U32 => a + 1
  fun number(a: U32): U32 => a

interface I
  fun plain(a: U32): (U32 | None | String)
  fun tuple(a: (U32, U32)): (U32, (U32 | None | String))
  fun generic[E: Any val](a: E): (E | None | String)
  fun @bare(a: U32): (U32 | None | String)
  fun maybe(a: U32): (U32 | String) ?
  fun number(a: U32): U32

primitive Calls
  fun apply[X: I box](x: X): String =>
    let t = x.tuple((3, 4))
    " ".join([
      string(x.plain(1))
      string(t._1) + "," + string(t._2)
      string(x.generic[U32](2))
      string(x.bare(6))
      try string(x.maybe(7)?) else "error" end
      try string(x.maybe(70)?) else "error" end
      string(x.number(8))
    ].values())

  // Only one member of the union is a type parameter.
  fun one_member[X: I box](x: (X | C box)): String => string(x.plain(1))

  fun string(a: (U32 | None | String)): String => a.string()

// No object can be a (NoResult1 & NoResult2) or a (OneArgument & TwoArguments),
// but a union with one of them still has the objects of its other members.
interface NoResult1
  fun plain(a: U32): U32

interface NoResult2
  fun plain(a: U32): String

interface OneArgument
  fun plain(a: (U32 | None)): (U32 | None)

interface TwoArguments
  fun plain(a: U32, b: U32): U32

interface HasPlain
  fun plain(a: U32): (U32 | None | String)

primitive OtherMembers
  fun apply[X: HasPlain box](x: X): String => Calls.string(x.plain(9))

// Each of these has an eq method that takes more than the U32 or None that the
// pattern is compared with.
class Is1
  new create() => None
  fun eq(a: (U32 | None | U64)): Bool =>
    match a
    | let n: U32 => n == 1
    else
      true
    end

class Is2
  new create() => None
  fun eq(a: (U32 | None | String)): Bool =>
    match a
    | let n: U32 => n == 2
    else
      true
    end

interface TakesU32
  fun eq(a: U32): Bool

primitive Matches
  fun apply[X: TakesU32 box](x: X, a: (U32 | None)): String =>
    match a
    | x => "yes"
    else
      "no"
    end

// Both is a (TakesU32OrNone & TakesString), and only the size_of of TakesString
// takes a String.
interface TakesU32OrNone
  fun size_of(a: (U32 | None)): (U32 | None)
  fun one() => None

interface TakesString
  fun size_of(a: (U32 | None | String)): (U32 | None | Bool)
  fun two() => None

class Both
  new create() => None
  fun one() => None
  fun two() => None

  fun size_of(a: (U32 | None | String)): (U32 | None) =>
    match a
    | let s: String => s.size().u32()
    end

class Other
  new create() => None

  fun size_of(a: (String | U64)): (U32 | U64) =>
    match a
    | let s: String => s.size().u64() + 10
    | let n: U64 => n
    end

interface SizeOf
  fun size_of(a: String): (U32 | None | Bool | U64)

primitive Sizes
  fun first[X: SizeOf box](x: ((TakesU32OrNone box & TakesString box) | X))
    : String
  =>
    x.size_of("abc").string()

  fun last[X: SizeOf box](x: (X | (TakesString box & TakesU32OrNone box)))
    : String
  =>
    x.size_of("abc").string()

// `this` is `box` for both members, because one is `ref` and the other `val`.
class T

interface Plain
  fun view(a: T val): T box

interface Viewed
  fun view(a: this->T): this->T

class ViewsVal
  new create() => None
  fun view(a: T val): T val => a

class ViewsThis
  new create() => None
  fun view(a: this->T): this->T => a

primitive View
  fun plain_first(x: (Plain ref | Viewed val)): String =>
    let t: T val = recover T end
    (x.view(t) is t).string()

  fun viewed_first(x: (Viewed val | Plain ref)): String =>
    let t: T val = recover T end
    (x.view(t) is t).string()

// `this->T` is `T box` here. The method of PlainVal returns a more specific
// type, and the method of Viewed takes a less specific one, so neither is a
// subtype of the other.
interface PlainVal
  fun view(a: T val): T val

interface HasView
  fun view(a: T iso): T box

primitive ViewInGeneric
  fun apply[X: HasView #read](x: X): String =>
    let t: T iso = recover T end
    let same: T tag = t
    (x.view(consume t) is same).string()

actor Sum
  let _main: Main
  new create(main: Main) => _main = main
  be send(a: (U32 | None), b: Array[U32] val) =>
    _main.received(match a | let n: U32 => n else 0 end + b.size().u32())

actor Times
  let _main: Main
  new create(main: Main) => _main = main
  be send(a: (U32 | String), b: (Array[U32] val | None)) =>
    _main.received(match a | let n: U32 => n * 10 else 0 end)

// Function.send isn't a behavior. Sum.send and Times.send are.
actor Function
  let _main: Main
  new create(main: Main) => _main = main
  fun tag send(a: (U32 | Bool), b: Array[U32] val) =>
    forward(match a | let n: U32 => n * 100 else 0 end)

  be forward(n: U32) => _main.received(n)

interface tag Receiver
  fun tag send(a: U32, b: Array[U32] val)

primitive Send
  fun apply[X: Receiver](x: X) => x.send(3, [1; 2])

actor Main
  let _env: Env
  var _sum: U32 = 0
  var _count: U32 = 0

  new create(env: Env) =>
    _env = env
    env.out.print(Calls[(A box | B box | C box)](A))
    env.out.print(Calls[(A box | B box | C box)](B))
    env.out.print(Calls[(C box | B box | A box)](C))
    env.out.print(Calls[(C box | B box | A box)](B))
    env.out.print(Calls[(C box | B box | A box)](A))
    env.out.print(Calls[(B box | A box)](A))
    env.out.print(Calls.one_member[A box](A))
    env.out.print(Calls.one_member[A box](C))
    env.out.print(Calls.one_member[(B box | A box)](B))
    env.out.print(OtherMembers[((NoResult1 box & NoResult2 box) | B box)](B))
    env.out.print(OtherMembers[
      (B box | A box | (OneArgument box & TwoArguments box))](A))
    env.out.print(OtherMembers[
      ((TwoArguments box & OneArgument box) | B box | A box)](A))
    env.out.print(" ".join([
      Matches[(Is1 box | Is2 box)](Is1, 1)
      Matches[(Is1 box | Is2 box)](Is2, 1)
      Matches[(Is1 box | Is2 box)](Is2, None)
    ].values()))
    env.out.print(" ".join([
      Sizes.first[Other box](Other)
      Sizes.first[Other box](Both)
      Sizes.last[Other box](Other)
      Sizes.last[Other box](Both)
    ].values()))
    env.out.print(" ".join([
      View.plain_first(ViewsVal)
      View.plain_first(recover ViewsThis end)
      View.viewed_first(ViewsVal)
      View.viewed_first(recover ViewsThis end)
      ViewInGeneric[(PlainVal ref | Viewed val)](ViewsVal)
      ViewInGeneric[(PlainVal ref | Viewed val)](recover ViewsThis end)
      ViewInGeneric[(Viewed val | PlainVal ref)](ViewsVal)
      ViewInGeneric[(Viewed val | PlainVal ref)](recover ViewsThis end)
    ].values()))
    Send[(Sum | Times)](Sum(this))
    Send[(Sum | Times)](Times(this))
    Send[(Sum | Function | Times)](Sum(this))
    Send[(Sum | Function | Times)](Function(this))
    Send[(Function | Times)](Function(this))
    Send[(Function | Times)](Times(this))

  be received(n: U32) =>
    _sum = _sum + n
    _count = _count + 1

    if _count == 6 then
      _env.out.print(_sum.string())
    end
