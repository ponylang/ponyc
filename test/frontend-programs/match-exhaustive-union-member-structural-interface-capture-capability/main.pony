// With A and B both U8, each pattern can match both members of the operand,
// one val and one ref, so neither capture can tell them apart without
// checking the capability at run time. The match has no else, so a case
// that never matched would leave a value with no case to run.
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
    | let y: Reader[B] ref => "ref"
    | let z: Reader[A] val => "val"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[U8, U8](Items[U8](2)))
