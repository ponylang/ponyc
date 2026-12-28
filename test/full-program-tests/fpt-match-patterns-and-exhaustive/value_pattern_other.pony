use "other"

class MP34Inherits is MP34Published
  new create() => None
  fun value(): U32 => 1

primitive MP34Run
  fun apply(out: _SyncOut) =>
    out.push("value-pattern-with-private-types", " ".join([
      MP34Inherits.matches_union(1)
      MP34Inherits.matches_union(2)
      MP34Inherits.matches_intersection(1)
      MP34Inherits.matches_intersection(2)
    ].values()))
