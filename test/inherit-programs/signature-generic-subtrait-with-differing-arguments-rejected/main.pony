// Pair gets Gen's label under two sets of type arguments. Direct, and Same for
// Through, give Pair type arguments that make the sets the same. Direct and
// Through still don't get Gen's body. Expects one error for each.
trait Gen[A: Any val]
  fun label(): String => "gen"

trait Pair[A: Any val, B: Any val] is (Gen[A] & Gen[B])
trait Same is Pair[U8, U8]

class Direct is Pair[U8, U8]
  new create() => None

primitive Through is Same

actor Main
  new create(env: Env) =>
    env.out.print(Direct.label() + Through.label())
