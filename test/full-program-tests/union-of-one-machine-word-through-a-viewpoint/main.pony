// A viewpoint and a `!` can change the capabilities of a union's members. The
// union has to be stored in the same way before and after. ponyc simplifies a
// union in the type of a field, but not one that a type argument makes.
//
// With `(Source ref & Any ref)` for `A`, `A->U64` is `(U64 & U64)`, which has
// to be stored as one `U64`. The same goes for a tuple and a class, and inside
// an alias.

type OrBox[A: Any #read] is (A | U64 box)
type Mixed is OrBox[U64]

class Holder
  let array: Array[Mixed] = Array[Mixed]
  var field: Mixed = 0

  fun ref put(value: U64) =>
    array.push(value)
    field = value

  fun whole(): this->Array[Mixed] => array

  fun first(): this->Mixed ? => array(0)?

  fun last(): this->Mixed => field

primitive Copy
  fun apply[A: Any #share](value: A): Array[A!] =>
    let array = Array[A!]
    array.push(value)
    array

type Aliased[A: Any #any] is A!

class Item
  let value: U64

  new create() => value = 10
  new other() => value = 11

interface Source
  fun word(): Aliased[this->U64]
  fun pair(): Aliased[this->(String, U64)]
  fun item(): Aliased[this->Item ref]

class Values
  let _item: Item = Item.other()

  fun word(): Aliased[this->U64] => 8
  fun pair(): Aliased[this->(String, U64)] => ("nine", 9)
  fun item(): Aliased[this->Item ref] => _item

primitive Read
  fun apply[A: Source #read](source: A): Bool =>
    let words = [source.word()]
    let pairs = [source.pair()]
    (let name, let number) = source.pair()

    try
      ((words(0)? + 1) == 9) and (pairs(0)?._1 == "nine") and
        (pairs(0)?._2 == 9) and (name == "nine") and (number == 9) and
        (source.word() is source.word()) and (source.item().value == 11) and
        (source.item().create().value == 10)
    else
      false
    end

primitive Is
  fun apply(value: Any box, expected: U64): Bool =>
    match value
    | let n: U64 box => n == expected
    else false
    end

actor Main
  new create(env: Env) =>
    let holder: Holder val =
      recover val
        let h: Holder ref = Holder
        h.put(5)
        h.put(6)
        h
      end
    let clone = holder.array.clone()
    let readable: Array[Mixed] box = holder.array
    let clone_of_readable = readable.clone()
    let slice = holder.array.slice(1)
    let copy: Array[U64] = Copy[(U64 | U64)](7)

    try
      if Is(holder.first()?, 5) and Is(holder.last(), 6) and
        Is(holder.whole()(1)?, 6) and Is(clone(0)?, 5) and Is(clone(1)?, 6) and
        Is(clone_of_readable(1)?, 6) and Is(slice(0)?, 6) and
        (copy(0)? == 7) and
        Read[(Source ref & Any ref)](Values) and
        Read[Source val](Values)
      then
        env.exitcode(1)
      end
    end
