// Generic code makes a bare call on an intersection. The call is checked
// against one member's method, and the compiler picks the other's, which has
// other types. A release build rejects a \noalloc\ method that can allocate,
// and it must not reject any of these.

type Bytes is Array[U8] val

// Only the parameter of T's method doesn't fit the call. The caller boxes the
// result, and that box doesn't have to be on the heap.
trait ResultT
  fun \noalloc\ @m(a: (U32, String)): U64

interface ResultI
  fun @m(a: (U32, Bytes)): (U64 | None)

class Result1 is ResultT
  new create() => None
  fun \noalloc\ @m(a: (U32, (String | Bytes))): U64 => a._1.u64()

class Result2 is ResultT
  new create() => None
  fun \noalloc\ @m(a: (U32, (String | Bytes))): U64 => a._1.u64() + 1

primitive Results
  fun \noalloc\ noalloc(x: (ResultT & ResultI), y: Bytes): U64 =>
    generic[(ResultT & ResultI)](x, y)

  fun generic[X: ResultI ref](x: X, y: Bytes): U64 =>
    match x.m((1, y))
    | let n: U64 => n
    else
      0
    end

// The first element of the tuple fits both methods, and only I's boxes it.
trait ArgumentT
  fun \noalloc\ @m(a: (U64, String)): U32

interface ArgumentI
  fun @m(a: ((U64 | None), Bytes)): U32

class Argument1 is ArgumentT
  new create() => None
  fun \noalloc\ @m(a: ((U64 | None), (String | Bytes))): U32 =>
    match a._1
    | let n: U64 => n.u32()
    else
      7
    end

class Argument2 is ArgumentT
  new create() => None
  fun \noalloc\ @m(a: ((U64 | None), (String | Bytes))): U32 =>
    match a._1
    | let n: U64 => n.u32() + 1
    else
      8
    end

primitive Arguments
  fun \noalloc\ noalloc(x: (ArgumentT & ArgumentI), y: Bytes): U32 =>
    generic[(ArgumentT & ArgumentI)](x, y)

  fun generic[X: ArgumentI ref](x: X, y: Bytes): U32 => x.m((3, y))

// T's method takes an object and the call passes a number. The caller boxes the
// number, as it does in a call on the class.
interface val Named
  fun name(): String

trait ObjectT
  fun \noalloc\ @m(a: Named): U32

trait ObjectI
  fun @m(a: U64): U32

class Object is (ObjectT & ObjectI)
  new create() => None
  fun \noalloc\ @m(a: (Named | U64)): U32 =>
    match a
    | let n: U64 => n.u32()
    else
      0
    end

primitive Objects
  fun \noalloc\ noalloc(x: (ObjectT & ObjectI), n: U64): U32 =>
    generic[(ObjectT & ObjectI)](x, n)

  fun generic[X: ObjectI ref](x: X, n: U64): U32 => x.m(n)

// The first element of a tuple that the method returns fits both methods.
interface val One
  fun one(): U64

interface val Two
  fun two(): U64

class val Both
  new val create() => None
  fun one(): U64 => 1
  fun two(): U64 => 2

trait ElementT
  fun \noalloc\ @m(a: Both): (U64, One)

interface ElementI
  fun @m(a: Both): ((U64 | None), Two)

class Element1 is ElementT
  new create() => None
  fun \noalloc\ @m(a: Both): (U64, Both) => (5, a)

class Element2 is ElementT
  new create() => None
  fun \noalloc\ @m(a: Both): (U64, Both) => (6, a)

primitive Elements
  fun \noalloc\ noalloc(x: (ElementT & ElementI), a: Both): U64 =>
    generic[(ElementT & ElementI)](x, a)

  fun generic[X: ElementI ref](x: X, a: Both): U64 =>
    (let n, let t) = x.m(a)
    match n
    | let k: U64 => k + t.two()
    else
      0
    end

// NotT satisfies I but doesn't implement T. A call on I boxes the U128 that
// NotT's method returns, and that box can be on the heap.
type SomeNumber is (U8 | U128 | None)

trait MarkedT
  fun \noalloc\ @m(a: (U8, U8, String)): (U8 | U128)

interface MarkedI
  fun @m(a: ((U8 | None), (U8 | None), Bytes)): SomeNumber

interface MarkedJ
  fun @m(a: (U8, (U8 | None), Bytes)): SomeNumber

class IsT is MarkedT
  new create() => None
  fun \noalloc\ @m(a: ((U8 | None), (U8 | None), (String | Bytes))): U8 => 9

class NotT
  new create() => None
  fun @m(a: ((U8 | None), (U8 | None), (String | Bytes))): U128 => 77

primitive Marks
  fun on_intersection(x: (MarkedT & MarkedI), y: Bytes): String =>
    generic[(MarkedT & MarkedI)](x, y)

  fun generic[X: MarkedJ ref](x: X, y: Bytes): String =>
    let a = x.m((1, 2, y))
    NumberString(a) + " " + OnInterface(y)

primitive NumberString
  fun apply(a: SomeNumber): String =>
    match a
    | let n: U8 => n.string()
    | let n: U128 => n.string()
    | None => "None"
    end

// The call above comes first, so MarkedI has the intersection's method before
// it has NotT as a subtype.
primitive OnInterface
  fun apply(y: Bytes): String => call(NotT, y)

  fun call(x: MarkedI, y: Bytes): String =>
    NumberString(x.m((None, None, y)))

actor Main
  new create(env: Env) =>
    let y: Bytes = [1; 2]
    env.out.print(Results.noalloc(Result1, y).string())
    env.out.print(Results.noalloc(Result2, y).string())
    env.out.print(Arguments.noalloc(Argument1, y).string())
    env.out.print(Arguments.noalloc(Argument2, y).string())
    env.out.print(Objects.noalloc(Object, env.args.size().u64() + 4).string())
    env.out.print(Elements.noalloc(Element1, Both).string())
    env.out.print(Elements.noalloc(Element2, Both).string())
    // A 32-bit target needs a box on the heap for a U8 in an object, so a call
    // of IsT's method through MarkedT isn't \noalloc\ there.
    env.out.print(
      ifdef ilp32 then "9 77" else Marks.on_intersection(IsT, y) end)
