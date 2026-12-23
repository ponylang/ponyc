// A union whose members are all one machine word is stored as that word. The
// type checker treats an array of the union and an array of the word as one
// type, so both have to store the numbers in the same way. Each number here is
// written through one of the types and read through another.

use @memcmp[I32](a: Pointer[(U64 | Word)] tag, b: Pointer[U64] tag, n: USize)

type Word is U64
type OrWord[A: Any val] is (A | U64)
type Words[A: Any val] is Array[OrWord[A]]

interface HasPush
  fun ref push(value: U64)

class Box[A]
  var value: A

  new create(value': A) =>
    value = consume value'

actor Main
  new create(env: Env) =>
    let words = Array[U64]

    let repeated: Array[(U64 | U64)] = words
    repeated.push(1)
    let aliased: Array[(U64 | Word)] = words
    aliased.push(2)
    let generic: Words[U64] = words
    generic.push(3)
    let has_push: HasPush = repeated
    has_push.push(4)
    let holder: Box[(U64 | U64)] = Box[U64](5)
    words.push(holder.value)

    let readable = Array[U64 box]
    let mixed: Array[(U64 | U64 box)] = readable
    mixed.push(6)

    let bools = Array[Bool]
    let repeated_bools: Array[(Bool | Bool)] = bools
    repeated_bools.push(true)

    var sum: U64 = 0
    for word in repeated.values() do sum = (sum * 10) + word end

    try
      if (sum == 12345) and (words(1)? == 2) and (readable(0)? == 6) and
        bools(0)? and
        (@memcmp(repeated.cpointer(), words.cpointer(), 40) == 0)
      then
        env.exitcode(1)
      end
    end
