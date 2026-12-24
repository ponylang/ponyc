use "collections"

// Each interface has several methods that return it with another type argument.
// Comparing a generic method introduces a type parameter, and the results of
// the methods are then compared with that as the type argument. If the check
// stopped before that ends, the program wouldn't compile.

interface Mappable[A]
  fun size(): USize
  fun map[B](): Mappable[B]
  fun pair[C](): Mappable[C]
  fun fold[D](): Mappable[D]

class One[A] is Mappable[A]
  fun size(): USize => 1
  fun map[B](): One[B] => One[B]
  fun pair[C](): One[C] => One[C]
  fun fold[D](): One[D] => One[D]

class Two[A]
  fun size(): USize => 2
  fun map[B](): Two[B] => Two[B]
  fun pair[C](): Two[C] => Two[C]
  fun fold[D](): Two[D] => Two[D]

interface Reversible[A]
  fun size(): USize
  fun map[B](): Reversible[B]
  fun rev(): Reversible[this->A!]

class Three[A]
  fun size(): USize => 3
  fun map[B](): Three[B] => Three[B]
  fun rev(): Three[this->A!] => Three[this->A!]

interface Flat[A]
  fun size(): USize
  fun filter(f: {(this->A!): Bool} box): Flat[this->A!]^
  fun flat_map[B](f: {(this->A!): List[B]} box): Flat[B]^

class Four[A]
  fun size(): USize => 4
  fun filter(f: {(this->A!): Bool} box): Four[this->A!]^ => Four[this->A!]
  fun flat_map[B](f: {(this->A!): List[B]} box): Four[B]^ => Four[B]

// A check of these methods gets to the same pairs of types again and again.
interface Pair[A, B]
  fun size(): USize
  fun map_left[C](): Pair[C, B]
  fun map_right[C](): Pair[A, C]
  fun swap(): Pair[B, A]

class Five[A, B]
  fun size(): USize => 5
  fun map_left[C](): Five[C, B] => Five[C, B]
  fun map_right[C](): Five[A, C] => Five[A, C]
  fun swap(): Five[B, A] => Five[B, A]

interface Seqish[A]
  fun size(): USize
  fun rev(): Seqish[this->A!]
  fun m0[B](): Seqish[B]
  fun m1[B](): Seqish[B]
  fun m2[B](): Seqish[B]
  fun m3[B](): Seqish[B]
  fun m4[B](): Seqish[B]
  fun m5[B](): Seqish[B]
  fun m6[B](): Seqish[B]
  fun m7[B](): Seqish[B]
  fun m8[B](): Seqish[B]

class Six[A]
  fun size(): USize => 6
  fun rev(): Six[this->A!] => Six[this->A!]
  fun m0[B](): Six[B] => Six[B]
  fun m1[B](): Six[B] => Six[B]
  fun m2[B](): Six[B] => Six[B]
  fun m3[B](): Six[B] => Six[B]
  fun m4[B](): Six[B] => Six[B]
  fun m5[B](): Six[B] => Six[B]
  fun m6[B](): Six[B] => Six[B]
  fun m7[B](): Six[B] => Six[B]
  fun m8[B](): Six[B] => Six[B]

actor Main
  new create(env: Env) =>
    let list = List[String]
    list.push("x")
    env.out.print(list.size().string())

    _mappable(env, One[String])
    _mappable(env, Two[String])

    let reversible: Reversible[String] = Three[String]
    env.out.print(reversible.rev().map[U8]().size().string())

    let flat: Flat[String] = Four[String]
    env.out.print(
      flat.filter({(s: String): Bool => true })
        .flat_map[U8]({(s: String): List[U8] => List[U8] })
        .size().string())

    let pair: Pair[U8, String] = Five[U8, String]
    env.out.print(
      pair.map_left[U16]().swap().map_right[U32]().size().string())

    let seqish: Seqish[String] = Six[String]
    env.out.print(seqish.rev().m0[U8]().rev().m8[U16]().size().string())

  fun _mappable(env: Env, m: Mappable[String]) =>
    env.out.print(m.map[U8]().pair[U16]().fold[U32]().size().string())
