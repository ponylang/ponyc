use "lib:addressof-intersection-method-additional"

// C calls the function with what the methods of both members take, so the value
// is an object.
use @addressof_intersection_call[I32](self: Any tag, value: (I32 | String),
  ...)

interface A
  fun add(x: I32): I32
  fun one()

interface B
  fun add(x: String): (I32 | None)
  fun two()

interface Count
  fun ref count(x: String): I32

// C can't call this one on an iso. Its argument could stay in the object.
interface CountFrom
  fun ref count(x: String box, from: I32 = 5): I32

class Counter
  var total: I32 = 0

  fun ref count(x: String box, from: I32 = 5): I32 =>
    total = total + from + x.size().i32()
    total

class Tens
  fun add(x: (I32 | String)): I32 =>
    match x
    | let n: I32 => n + 10
    | let s: String => -1
    end

  fun one() => None
  fun two() => None

class Twenties
  fun add(x: (I32 | String)): I32 =>
    match x
    | let n: I32 => n + 20
    | let s: String => -2
    end

  fun one() => None
  fun two() => None

interface Sized
  fun size(): USize

interface Named
  fun string(): String iso^

// `measure` of a (Long | Short) takes an I32, or a value that is both a Sized
// and a Named, such as a String.
class Long
  fun measure(x: (I32 | Sized box)): I32 =>
    match x
    | let n: I32 => n + 30
    | let s: Sized box => s.size().i32() + 30
    end

  fun generic[T: Any val](x: (I32 | Sized box | T)): I32 =>
    match x
    | let n: I32 => n + 50
    | let s: Sized box => s.size().i32() + 50
    else -5
    end

class Short
  fun measure(x: (I32 | Named val)): I32 =>
    match x
    | let n: I32 => n + 40
    | let s: Named val => s.string().size().i32() + 40
    end

  fun generic[U: Any val](x: (I32 | Named val | U)): I32 =>
    match x
    | let n: I32 => n + 60
    | let s: Named val => s.string().size().i32() + 60
    else -6
    end

primitive Take
  fun isect(x: (A box & B box)): I32 =>
    @addressof_intersection_call(x, I32(100), addressof x.add)

  fun union(x: ((A box & B box) | Tens box)): I32 =>
    @addressof_intersection_call(x, I32(100), addressof x.add)

  fun isolated(x: (Count iso & CountFrom iso)): I32 =>
    @addressof_intersection_call(x, "abc", addressof x.count)
    @addressof_intersection_call(x, "abcd", addressof x.count)

  fun each(x: (Long | Short), value: (I32 | String)): I32 =>
    @addressof_intersection_call(x, value, addressof x.measure)

  fun generic(x: (Long | Short), value: (I32 | String)): I32 =>
    @addressof_intersection_call(x, value, addressof x.generic[None])

  fun called(x: (A box & B box)): I32 =>
    x.add(200)

actor Main
  new create(env: Env) =>
    env.out.print(Take.isect(Tens).string())
    env.out.print(Take.isect(Twenties).string())
    env.out.print(Take.union(Tens).string())
    env.out.print(Take.union(Twenties).string())
    env.out.print(Take.called(Tens).string())
    env.out.print(Take.called(Twenties).string())
    env.out.print(Take.isolated(recover Counter end).string())
    env.out.print(Take.each(Long, 100).string())
    env.out.print(Take.each(Long, "abc").string())
    env.out.print(Take.each(Short, 100).string())
    env.out.print(Take.each(Short, "abcd").string())
    env.out.print(Take.generic(Long, "abc").string())
    env.out.print(Take.generic(Short, 100).string())
