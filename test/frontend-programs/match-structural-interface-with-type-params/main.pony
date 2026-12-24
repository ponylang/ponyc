// A class can provide an interface without declaring it, when each method
// returns a subtype of what the interface's method returns. With A and B
// both U8, an Items[A] val is a Reader[B] val.
interface Iter[T]
  fun next(): T ?

class ItemIter[T] is Iter[T]
  fun next(): T ? => error

interface Reader[T]
  fun items(): Iter[T]
  fun size(): USize

class Items[T]
  let _size: USize
  new create(size': USize) => _size = size'
  fun items(): ItemIter[T] => ItemIter[T]
  fun size(): USize => _size

primitive P
  fun f[A: Any val, B: Any val](x: (Items[A] val | None)): String =>
    match x
    | let y: Reader[B] val => "matched " + y.size().string()
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](recover val Items[U8](1) end))
    env.out.print(P.f[U8, U8](None))
