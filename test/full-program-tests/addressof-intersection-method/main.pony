use "lib:addressof-intersection-method-additional"

// C calls the function with what the methods of both members take, so the value
// is an object.
use @addressof_intersection_call[I32](self: Any tag, fn: Pointer[None],
  value: (I32 | String))

interface A
  fun add(x: I32): I32
  fun one()

interface B
  fun add(x: String): (I32 | None)
  fun two()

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

primitive Take
  fun isect(x: (A box & B box)): I32 =>
    @addressof_intersection_call(x, addressof x.add, I32(100))

  fun union(x: ((A box & B box) | Tens box)): I32 =>
    @addressof_intersection_call(x, addressof x.add, I32(100))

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
