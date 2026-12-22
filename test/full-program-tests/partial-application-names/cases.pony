use "target"

// Each alias but the last has the name of something in the class of a partial
// application: a parameter, also with another case, `apply` or `create`. The
// class has no `eq`, so that one doesn't clash either.
use a = "collections"
use bb = "collections"
use apply = "collections"
use create = "collections"
use eq = "collections"

trait Cases
  """
  A trait, because a type with a constructor can't be in a file that has an
  alias `create`.
  """
  fun passed(): Bool =>
    let t = Target
    let some = t~three(where c = 3, a = 1)
    let named = t~apply_first(where bB = 2)

    (t~three()(1, 2, 3) == 123)
      and (t~three(1)(2, 3) == 123)
      and (t~three(where bB = 2)(1, 3) == 123)
      and (some(2) == 123)
      and (some(where bB = 2) == 123)
      and (t~three(1)~apply(where c = 3)(where bB = 2) == 123)
      and (t~apply_first(1)(2) == 12)
      and (t~apply_first()(1) == 17)
      and (named(1) == 12)
      and (named(where apply = 1) == 12)
      and (Target~bare()(1, 2) == 12)
      and (Built~create(4)().a == 4)
      and (Built~create()(5).a == 5)
