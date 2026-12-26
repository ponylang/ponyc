// The ways to write a call that uses the bare method of one member of an
// intersection, and the types that can have such a call.
use @snprintf[I32](str: Pointer[U8] tag, size: USize, fmt: Pointer[U8] tag,
  ...)

interface Wide
  fun @m(a: (U32 | None) = 5): (U32 | None)
  fun @add(o: (U32 | None)): (U32 | None)
  fun @apply(o: (U32 | None)): (U32 | None)
  fun @update(o: (U32 | None), value: U32): (U32 | None)

interface Narrow
  fun @m(a: U32 = 6): U32
  fun @add(o: U32): U32
  fun @apply(o: U32): U32
  fun @update(o: U32, value: U32): U32

interface OrString
  fun @m(a: U32): (U32 | String)

interface OrBool
  fun @m(a: U32): (U32 | Bool)

interface Specialized[Z: Any val]
  fun @m(a: (U32 | None)): (U32 | None)
  fun @m(a: (U32 | None)): U32 iftype Z <: U8

type Both is (Wide & Narrow)

class Object
  new create() => None
  fun @m(a: (U32 | None) = 7): U32 => OrZero(a) + 1
  fun @add(o: (U32 | None)): U32 => OrZero(o) + 2
  fun @apply(o: (U32 | None)): U32 => OrZero(o) + 3
  fun @update(o: (U32 | None), value: U32): U32 => OrZero(o) + value

class Another
  new create() => None
  fun @m(a: U32 = 8): U32 => a + 50
  fun @add(o: U32): U32 => o
  fun @apply(o: U32): U32 => o
  fun @update(o: U32, value: U32): U32 => value

primitive Check
  // The default argument is the object's own, whichever method the call is
  // checked against.
  fun default_wide[X: Wide ref](x: X): String => Str(x.m())
  fun default_narrow[X: Narrow ref](x: X): String => Str(x.m())

  fun sugar[X: Narrow ref](x: X): String =>
    " ".join([
      (x + 1).string()
      x(1).string()
      (x(1) = 7).string()
    ].values())

  fun wide[X: Wide ref](x: X): String => Str(x.m(None))
  fun narrow[X: Narrow ref](x: X): String => Str(x.m(1))
  fun or_string[X: OrString ref](x: X): String => Str(x.m(2))
  fun or_bool[X: OrBool ref](x: X): String => Str(x.m(3))

  fun specialized[X: Specialized[U8] ref](x: X): String =>
    let n: U32 = x.m(None)
    n.string()

  fun not_specialized[X: Specialized[U16] ref](x: X): String => Str(x.m(4))

primitive OrZero
  fun apply(a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n
    else
      0
    end

primitive Str
  fun apply(a: Any val): String =>
    match a
    | let n: U32 => n.string()
    else
      "not a number"
    end

interface FirstOrNone
  fun @one(a: U32): ((U32 | None), U32)
  fun @two(a: U32): ((U32 | None), U32)

interface SecondOrNone
  fun @one(a: U32): (U32, (U32 | None))
  fun @two(a: U32): (U32, (U32 | None))

interface SecondOrString
  fun @one(a: U32): (U32, (U32 | String))
  fun @two(a: U32): (U32, (U32 | String))

interface BothAny
  fun @one(a: U32): (Any val, Any val)
  fun @two(a: U32): (Any val, Any val)

type Two is (FirstOrNone & SecondOrNone & SecondOrString)
type TwoAndAny is (Two & BothAny)

class TwoResults
  new create() => None
  fun @one(a: U32): (U32, U32) => (a, a + 1)
  fun @two(a: U32): (U32, U32) => (a, a + 2)

// Two is a member of TwoAndAny, so a call on TwoAndAny gives Two a method with
// the call's types. A call on Two can use it when its result has the same
// representation, but not the same type. The two methods have their calls in
// opposite orders, because only one of the orders gives Two the method first.
primitive SharedTypes
  fun one_or_none[X: SecondOrNone ref](x: X): String =>
    match x.one(8)
    | (let a: U32, let b: U32) => a.string() + " " + b.string()
    else
      "not a pair"
    end

  fun two_or_none[X: SecondOrNone ref](x: X): String =>
    match x.two(9)
    | (let a: U32, let b: U32) => a.string() + " " + b.string()
    else
      "not a pair"
    end

  fun one_or_string[X: SecondOrString ref](x: X): String =>
    match x.one(10)
    | (let a: U32, let b: U32) => a.string() + " " + b.string()
    else
      "not a pair"
    end

  fun two_or_string[X: SecondOrString ref](x: X): String =>
    match x.two(11)
    | (let a: U32, let b: U32) => a.string() + " " + b.string()
    else
      "not a pair"
    end

// Only the second member's methods can take SecondArgument. A call and an
// `addressof` share a method with that member's types. The two methods have the
// call and the `addressof` in opposite orders.
class val FirstArgument
class val SecondArgument

interface NumberOrNone
  fun @before[T: FirstArgument](a: (U32 | None)): (U32, (U32 | None))
  fun @after[T: FirstArgument](a: (U32 | None)): (U32, (U32 | None))

interface TwoNumbers
  fun @before[T: SecondArgument](a: U32): (U32, U32)
  fun @after[T: SecondArgument](a: U32): (U32, U32)

class Numbers
  new create() => None

  fun @before[T: Any val](a: (U32 | None)): (U32, U32) =>
    (OrZero(a), OrZero(a) + 1)

  fun @after[T: Any val](a: (U32 | None)): (U32, U32) =>
    (OrZero(a), OrZero(a) + 2)

primitive AddressOf
  fun before(x: (NumberOrNone & TwoNumbers)) =>
    @snprintf("".cstring(), 0, "%p".cstring(),
      addressof x.before[SecondArgument])

  fun after(x: (NumberOrNone & TwoNumbers)) =>
    @snprintf("".cstring(), 0, "%p".cstring(),
      addressof x.after[SecondArgument])

  fun call_before[X: TwoNumbers ref](x: X): String =>
    (let a, let b) = x.before[SecondArgument](7)
    a.string() + " " + b.string()

  fun call_after[X: TwoNumbers ref](x: X): String =>
    (let a, let b) = x.after[SecondArgument](8)
    a.string() + " " + b.string()

// The two tuple types have the same representation. The method matches on the
// type of the tuple that it gets.
interface WithString
  fun @m(a: (U32, String)): String

interface WithArray
  fun @m(a: (U32, Array[U8] val)): String

class AnyTuple
  new create() => None
  fun @m(a: Any val): String =>
    match a
    | (let n: U32, let s: String) => "string " + n.string()
    | (let n: U32, let s: Array[U8] val) => "array " + n.string()
    else
      "neither"
    end

primitive TupleTypes
  fun string[X: WithString ref](x: X): String => x.m((1, "a"))
  fun array[X: WithArray ref](x: X, a: Array[U8] val): String => x.m((2, a))

// The call is checked against JustNone's method. A release build checks that
// `through` doesn't allocate.
primitive Other

trait OtherOrNone
  fun \noalloc\ @m(a: (U32, Other)): (None | Other)

interface JustNone
  fun @m(a: (U32, Other)): None

class IsNone is OtherOrNone
  new create() => None
  fun \noalloc\ @m(a: (U32, (Other | None))): None => None

class AlsoNone is OtherOrNone
  new create() => None
  fun \noalloc\ @m(a: (U32, (Other | None))): None => None

primitive NoneResult
  fun call[X: JustNone ref](x: X): String =>
    x.m((1, Other))
    "called"

  fun \noalloc\ through(x: (OtherOrNone & JustNone)): String =>
    call[(OtherOrNone & JustNone)](x)

actor Main
  new create(env: Env) =>
    env.out.print(Check.default_wide[(Wide & Narrow)](Object))
    env.out.print(Check.default_wide[(Narrow & Wide)](Object))
    env.out.print(Check.default_narrow[(Wide & Narrow)](Object))
    env.out.print(Check.default_narrow[(Narrow & Wide)](Object))
    env.out.print(Check.sugar[(Wide & Narrow)](Object))
    env.out.print(Check.sugar[(Narrow & Wide)](Object))
    env.out.print(Check.wide[(OrBool & (Both & OrString))](Object))
    env.out.print(Check.narrow[(OrString & (OrBool & Both))](Object))
    env.out.print(Check.or_string[((Both & OrString) & OrBool)](Object))
    env.out.print(Check.or_bool[((OrString & Both) & OrBool)](Object))
    env.out.print(Check.narrow[((OrString & Both) | Another)](Object))
    env.out.print(Check.narrow[((OrString & Both) | Another)](Another))
    env.out.print(Check.specialized[(Specialized[U8] & OrString)](Object))
    env.out.print(Check.specialized[(OrString & Specialized[U8])](Object))
    env.out.print(Check.not_specialized[(OrString & Specialized[U16])](Object))
    AddressOf.before(Numbers)
    env.out.print(AddressOf.call_before[(NumberOrNone & TwoNumbers)](Numbers))
    env.out.print(AddressOf.call_after[(NumberOrNone & TwoNumbers)](Numbers))
    AddressOf.after(Numbers)
    let two: TwoAndAny = TwoResults
    env.out.print(SharedTypes.one_or_none[Two](two))
    env.out.print(SharedTypes.one_or_string[TwoAndAny](two))
    env.out.print(SharedTypes.two_or_string[TwoAndAny](two))
    env.out.print(SharedTypes.two_or_none[Two](two))
    let bytes: Array[U8] val = [1; 2]
    env.out.print(TupleTypes.string[(WithString & WithArray)](AnyTuple))
    env.out.print(TupleTypes.string[(WithArray & WithString)](AnyTuple))
    env.out.print(TupleTypes.array[(WithString & WithArray)](AnyTuple, bytes))
    env.out.print(TupleTypes.array[(WithArray & WithString)](AnyTuple, bytes))
    env.out.print(NoneResult.through(IsNone))
    env.out.print(NoneResult.through(AlsoNone))
