// A value pattern in generic code is checked with the constraint's eq method.
// It matches only what that method takes, whatever the type argument's method
// takes.
use "other"

class Data
  let _n: U32
  new create(n: U32) => _n = n
  fun is_one(): Bool => _n == 1

// Reads the Data. The operands are tags, so it must never get one.
class Reads
  new create() => None

  fun eq(a: (U32 | Data box)): Bool =>
    match a
    | let n: U32 => n == 1
    | let d: Data box => d.is_one()
    end

class AlsoReads
  new create() => None

  fun eq(a: (U32 | Data box)): Bool =>
    match a
    | let n: U32 => n == 2
    | let d: Data box => d.is_one()
    end

interface TakesU32
  fun eq(a: U32): Bool

primitive Matches
  fun apply[X: TakesU32 box](x: X, a: (U32 | Data tag)): String =>
    match a
    | x => "yes"
    else
      "no"
    end

  fun in_tuple[X: TakesU32 box](x: X, a: (U32 | Data tag)): String =>
    match (a, U32(3))
    | (x, 3) => "yes"
    else
      "no"
    end

class Inherits is Published
  new create() => None
  fun value(): U32 => 1

actor Main
  new create(env: Env) =>
    let data = Data(1)
    env.out.print(" ".join([
      Matches[Reads box](Reads, 1)
      Matches[Reads box](Reads, 2)
      Matches[Reads box](Reads, data)
    ].values()))
    env.out.print(" ".join([
      Matches[(Reads box | AlsoReads box)](AlsoReads, 1)
      Matches[(Reads box | AlsoReads box)](AlsoReads, 2)
      Matches[(Reads box | AlsoReads box)](AlsoReads, data)
    ].values()))
    env.out.print(" ".join([
      Matches.in_tuple[Reads box](Reads, 1)
      Matches.in_tuple[Reads box](Reads, data)
    ].values()))

    // The patterns in the other package have private types.
    env.out.print(" ".join([
      Inherits.matches_union(1)
      Inherits.matches_union(2)
      Inherits.matches_intersection(1)
      Inherits.matches_intersection(2)
    ].values()))
