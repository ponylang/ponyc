// A struct in a boxed tuple is the same as another one if it has the same type
// and is at the same address. The exit code is the number of the first check
// that fails, or 100.
use @pony_exitcode[None](code: I32)
// This returns 'to'.
use @memmove[Pointer[U8] tag](to: Object tag, from: Object tag, size: USize)

struct Inner
  let x: U64 = 1

struct Outer
  embed inner: Inner = Inner

class Object
  let x: U64 = 1

class X
class val A
class val B

struct Generic[T]
  let x: U64 = 1

type Pointers is
  ( (Pointer[U8] tag, U8)
  | (Pointer[U16] tag, U8)
  | (Any tag, U8)
  | (Object tag, U8)
  | (NullablePointer[Inner] tag, U8)
  | None )

type Structs is ((Inner tag, U8) | (Outer tag, U8) | (U8, Inner tag) | None)

type AB is (A | B)
type BA is (B | A)

// Both tuples with a Pointer in them are named through an alias.
type Id[T] is T
type Nested is
  ( ((Pointer[U32] tag, U8), U8)
  | ((Pointer[String] tag, U8), U8)
  | None )

// A type argument X iso^ isn't in the name of a type, so Two[X tag, X iso] and
// Two[X tag, X iso^] have one descriptor. Two[X iso!, X iso^] has another name,
// and is the same type as the second one only. Which type the compiler sees
// first depends on the order of the calls, so Pair has the other order.
struct Two[T, U]
  let x: U64 = 1

struct Pair[T, U]
  let x: U64 = 1

primitive UsesOtherTwo
  fun apply(x: Two[X tag, X iso] tag): USize => digestof x

primitive UsesOtherPair
  fun apply(x: Pair[X tag, X iso] tag): USize => digestof x

primitive SharedName
  fun two(x: Two[X tag, X iso^] tag): Bool =>
    let x': Two[X iso!, X iso^] tag = x
    let t: ((Two[X tag, X iso^] tag, U8) | None) = (x, 1)
    let t': ((Two[X iso!, X iso^] tag, U8) | None) = (x', 1)
    (x is x') and (t is t') and (t' is t) and (not (t isnt t')) and
      ((x, U8(1)) is t') and (t is (x', U8(1)))

  fun pair(x: Pair[X tag, X iso^] tag): Bool =>
    let x': Pair[X iso!, X iso^] tag = x
    let t: ((Pair[X tag, X iso^] tag, U8) | None) = (x, 1)
    let t': ((Pair[X iso!, X iso^] tag, U8) | None) = (x', 1)
    (x is x') and (t is t') and (t' is t) and (not (t isnt t')) and
      ((x, U8(1)) is t') and (t is (x', U8(1)))

// The compiler can compare One with FourDeep and with Three, and can't say
// whether FourDeep is Three. The program doesn't use a Generic[One].
class val Box[T]
type One is (A | Box[One])
type FourDeep is
  (A | Box[(A | Box[(A | Box[(A | Box[FourDeep])])])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

class Holder
  let _s: Generic[FourDeep] tag = Generic[FourDeep]
  fun get(): Generic[FourDeep] tag => _s
  fun boxed(): ((Generic[FourDeep] tag, U8) | None) => (_s, 1)

interface HasOne
  fun get(): Generic[One] tag

interface HasThree
  fun get(): Generic[Three] tag

primitive Same
  // With X iso for T, Generic[T!] is the same type as Generic[X tag].
  fun aliased[T](
    l: ((Generic[T!] tag, U8) | None),
    r: ((Generic[X tag] tag, U8) | None))
    : Bool
  =>
    l is r

actor Main
  var _failed: I32 = 0
  var _count: I32 = 0

  new create(env: Env) =>
    let p8: Pointer[U8] tag = Pointer[U8]
    let p16: Pointer[U16] tag = Pointer[U16]
    let np: NullablePointer[Inner] tag = NullablePointer[Inner].none()
    let t8: Pointers = (p8, 1)
    let t8': Pointers = (p8, 1)
    let t16: Pointers = (p16, 1)
    let tnp: Pointers = (np, 1)
    check(not (p8 is p16))
    check(not (t8 is t16))
    check(not (t16 is t8))
    check(not (t8 is tnp))
    check(t8 is t8')
    check(t16 is t16)
    check(tnp is tnp)
    check(not ((p8, U8(1)) is t16))
    check((p8, U8(1)) is t8)
    check(t8 is (p8, U8(1)))
    check(not (t8 is (p8, U8(2))))

    // A pointer that holds the address of an object isn't the object.
    let object': Object tag = Object
    let any: Any tag = object'
    let to_object = @memmove(object', object', 0)
    let tp: Pointers = (to_object, 1)
    let to: Pointers = (object', 1)
    let ta: Pointers = (any, 1)
    check(not (tp is to))
    check(not (to is tp))
    check(not (tp is ta))
    check(not (ta is tp))
    check(to is ta)
    check(ta is to)
    check(tp is tp)

    // An embedded struct can be at the same address as the one it's in.
    let outer = Outer
    let ti: Structs = (outer.inner, 1)
    let ti': Structs = (outer.inner, 1)
    let to': Structs = (outer, 1)
    check(not (ti is to'))
    check(not (to' is ti))
    check(ti is ti')
    check(to' is to')
    check(not (ti is (1, outer.inner)))

    // Equivalent types.
    let gab: Generic[AB] tag = Generic[AB]
    let gba: Generic[BA] tag = gab
    let tab: ((Generic[AB] tag, U8) | None) = (gab, 1)
    let tba: ((Generic[BA] tag, U8) | None) = (gba, 1)
    check(tab is tba)
    check(tba is tab)
    let gx: Generic[X tag] tag = Generic[X tag]
    check(Same.aliased[X iso]((gx, 1), (gx, 1)))
    check(not Same.aliased[X iso]((gx, 1), (Generic[X tag], 1)))

    // Types that share a name.
    check(SharedName.two(Two[X tag, X iso^]))
    UsesOtherTwo(Two[X tag, X iso])
    UsesOtherPair(Pair[X tag, X iso])
    check(SharedName.pair(Pair[X tag, X iso^]))

    // Types that the type checker can't compare.
    let holder: Holder = Holder
    let has_one: HasOne = holder
    let has_three: HasThree = has_one
    let deep = holder.boxed()
    let deep': ((Generic[Three] tag, U8) | None) = (has_three.get(), 1)
    check(holder.get() is has_three.get())
    check(deep is deep')
    check(deep' is deep)
    check((holder.get(), U8(1)) is deep')
    check(not (deep is Holder.boxed()))

    // The type of each tuple is written in two ways.
    let m: Pointer[U32] tag = Pointer[U32]
    let n: Pointer[String] tag = Pointer[String]
    let tm: (Id[(Pointer[Id[U32]] tag, U8)], U8) = ((m, 1), 1)
    let tn: (Id[(Pointer[Id[String]] tag, U8)], U8) = ((n, 1), 1)
    let pm: ((Pointer[U32] tag, U8), U8) = ((m, 1), 1)
    let pn: ((Pointer[String] tag, U8), U8) = ((n, 1), 1)
    let am: Nested = tm
    let an: Nested = tn
    let bm: Nested = pm
    let bn: Nested = pn
    check(am is bm)
    check(an is bn)
    check(not (am is an))
    check(not (bm is bn))
    check(not (am is bn))

    @pony_exitcode(if _failed == 0 then 100 else _failed end)

  fun ref check(ok: Bool) =>
    _count = _count + 1
    if (not ok) and (_failed == 0) then _failed = _count end
