// The compiler can't decide whether the two bare lambda types in a Pair are
// related. With each combination of answers, the C is always mutable, so the
// program compiles. The compile time must not double with each Pair.
class W[A]

interface GrowTwo[A]
  fun f(): GrowTwo[W[A]]

interface GrowThree[A]
  fun f(): GrowThree[W[A]]

// The A beside each lambda keeps the types of the Pairs apart.
type Pair[A] is
  ((@{(GrowTwo[A]): None}, A) | (@{(GrowThree[A]): None}, A) | None)

class C

type Two is @{(GrowTwo[U8]): None}
type Three is @{(GrowThree[U8]): None}

// Each Level has the one below it in both tuples.
type Level0 is ((Two, C ref) | (Three, C ref) | None)
type Level1 is ((Two, Level0) | (Three, Level0) | None)
type Level2 is ((Two, Level1) | (Three, Level1) | None)
type Level3 is ((Two, Level2) | (Three, Level2) | None)
type Level4 is ((Two, Level3) | (Three, Level3) | None)
type Level5 is ((Two, Level4) | (Three, Level4) | None)
type Level6 is ((Two, Level5) | (Three, Level5) | None)
type Level7 is ((Two, Level6) | (Three, Level6) | None)

actor Main
  let _held:
    ( ( String, Pair[U8], Pair[I8], Pair[U16], Pair[I16], Pair[U32], Pair[I32],
        Pair[U64], Pair[I64], Pair[U128], Pair[I128], C ref )
    | ( String, Pair[U8], Pair[I8], Pair[U16], Pair[I16], Pair[U32], Pair[I32],
        Pair[U64], Pair[I64], Pair[U128], Pair[I128], C val )
    | None ) = None

  let _levels: Level7 = None

  new create(env: Env) =>
    C
