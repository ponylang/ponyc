// With A and B both U8, the first member of the operand can match the
// capture too: its second element, an Items[A] val, is a Reader[B] val.
// That member holds A, so it isn't a subtype of the capture for every type
// argument, and binding it whole would need a layout conversion.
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

type Whole[B: Any val] is (Any val, Reader[B] val)

primitive P
  fun f[A: Any val, B: Any val](x: ((A, Items[A] val) | (U8, Items[B] val)))
    : String
  =>
    match x
    | let t: Whole[B] => "matched"
    else
      "no match"
    end

actor Main
  new create(env: Env) =>
    let items: Items[U8] val = recover val Items[U8](1) end
    env.out.print(P.f[U8, U8]((U8(1), items)))
