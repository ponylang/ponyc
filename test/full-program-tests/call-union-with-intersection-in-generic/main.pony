interface val Wide
  fun u8(): U8

interface val HasU16
  fun u16(): U16

interface Fallible
  fun get(): Stringable val ?

// In generic code, the guard isn't decided yet, so a call uses the method
// without a guard. That method isn't partial.
trait Guarded[A: Any val]
  fun get(): (Stringable val & Wide)
  fun get(): U32 iftype A <: HasU16 => 7

class Both[A: Any val] is Guarded[A]
  fun get(): (Stringable val & Wide) => U64(9)
  fun get(): U32 iftype A <: HasU16 => 7

class Other
  fun get(): U16 => 5

primitive Get[A: Any val]
  fun apply(x: ((Fallible & Guarded[A]) | Other)): String =>
    x.get().string()

class Item
  let name: String
  new create(name': String) => name = name'

interface Viewed
  fun box item(x: this->Item ref): this->Item ref
  fun box one()

interface Marked
  fun box two()

class Reader
  fun box item(x: this->Item ref): this->Item ref => x
  fun box one() => None
  fun box two() => None

// With a ref receiver, its method and Viewed's have no common signature.
class ValReader
  fun val item(x: Item val): Item val => x

primitive GetItem
  fun apply(x: ((Viewed val & Marked val) | ValReader val), y: Item val)
    : String
  =>
    x.item(y).name

actor Main
  new create(env: Env) =>
    env.out.print(Get[U8](Other))
    env.out.print(Get[U8](Both[U8]))
    env.out.print(Get[String](Other))
    env.out.print(Get[String](Both[String]))

    let item = recover val Item("item") end
    env.out.print(GetItem(recover val Reader end, item))
    env.out.print(GetItem(recover val ValReader end, item))
