// With A and B both U8, an Items[A] val and an Items[B] ref are both
// Reader[B] values, and both capabilities are box, so the case matches
// either.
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
  fun f[A: Any val, B: Any val](x: (Items[A] val | Items[B] ref)): String =>
    match x
    | let y: Reader[B] box => "matched " + y.size().string()
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](Items[U8](2)))
    env.out.print(P.f[U8, U8](recover val Items[U8](3) end))
