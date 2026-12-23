// A viewpoint and a `!` can change the capabilities of a union's members. The
// union has to be stored in the same way before and after. ponyc simplifies a
// union in the type of a field, but not one that a type argument makes.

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
        Is(clone_of_readable(1)?, 6) and Is(slice(0)?, 6) and (copy(0)? == 7)
      then
        env.exitcode(1)
      end
    end
