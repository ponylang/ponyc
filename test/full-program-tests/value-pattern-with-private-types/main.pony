// A class inherits a match whose value pattern has a type that is private to
// another package.
use "other"

class Inherits is Published
  new create() => None
  fun value(): U32 => 1

actor Main
  new create(env: Env) =>
    env.out.print(" ".join([
      Inherits.matches_union(1)
      Inherits.matches_union(2)
      Inherits.matches_intersection(1)
      Inherits.matches_intersection(2)
    ].values()))
