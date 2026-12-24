// The clauses of each guard name type parameters that depend on each other: X
// is a P, Y is an X, or one clause names another's type parameter. Each line
// has the result of a call on the class and of a call through a trait. Expects:
// - 1 1 for the first six lines, where the type arguments satisfy the guard;
// - 0 0 for the seventh, where they satisfy only one of its clauses;
// - 1 1 for the eighth and the ninth, where the type arguments of a trait in
//   between make two clauses name each other's type parameters;
// - 1 1 for the tenth, where X! is a Circle tag and Y is a Shape iso. A bound
//   on X! isn't a bound on X, so it isn't one on Y either;
// - 0 0 for the eleventh and 2 2 for the last, where no type satisfies the
//   guard of the trait's specialization. NoBody has no body for it, and TwoSets
//   takes it under two sets of type arguments.
actor Main
  new create(env: Env) =>
    let forward: TForward[String] = Forward[String]
    show(env, Forward[String].f[String, String](), forward.f[String, String]())

    let backward: TBackward[String] = Backward[String]
    show(env, Backward[String].f[String, String](),
      backward.f[String, String]())

    let through: TThrough[String] = Through[String]
    show(env, Through[String].f[String, String](), through.f[String, String]())

    let union: TInUnion[String] = InUnion[String]
    show(env, InUnion[String].f[String, String](), union.f[String, String]())

    let right: TRightSide[String, String] = RightSide[String, String]
    show(env, RightSide[String, String].f[String, String](),
      right.f[String, String]())

    let argument: TInArgument[U8, Array[U8] val] = InArgument[U8, Array[U8] val]
    show(env, InArgument[U8, Array[U8] val].f[U8, U8](), argument.f[U8, U8]())

    let other: TForward[U8] = Forward[U8]
    show(env, Forward[U8].f[U8, U8](), other.f[U8, U8]())

    let mutual: Swapped[U8, U8] = Mutual[U8, U8]
    show(env, Mutual[U8, U8].f[U8, U8](), mutual.f[U8, U8]())

    let mutual_string: Swapped[String, String] = Mutual[String, String]
    show(env, Mutual[String, String].f[String, String](),
      mutual_string.f[String, String]())

    let aliased: TAliased = Aliased
    show(env, Aliased.f[Circle iso, Circle iso](),
      aliased.f[Circle iso, Circle iso]())

    let no_body: TNoBody[U8] = NoBody[U8]
    show(env, NoBody[U8].f[U8](), no_body.f[U8]())

    let two_sets: TTwoSets[U8, U16] = TwoSets[U8]
    show(env, TwoSets[U8].f[U8](), two_sets.f[U8]())

  fun show(env: Env, direct: U8, through_trait: U8) =>
    env.out.print(direct.string() + " " + through_trait.string())

trait val TForward[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: Stringable val and X <: String => 1

class val Forward[P: Any val] is TForward[P]

trait val TBackward[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype X <: String and P <: Stringable val => 1

class val Backward[P: Any val] is TBackward[P]

trait val TThrough[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype Y <: String and P <: Stringable val => 1

class val Through[P: Any val] is TThrough[P]

trait val TInUnion[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: (U8 | String) and X <: String => 1

class val InUnion[P: Any val] is TInUnion[P]

trait val TRightSide[P: Any val, Q: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8
    iftype P <: Q and X <: String and Q <: Stringable val
  =>
    1

class val RightSide[P: Any val, Q: Any val] is TRightSide[P, Q]

trait val TInArgument[P: Any val, Q: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8
    iftype Q <: Array[X] val and P <: Stringable val and X <: U8
  =>
    1

class val InArgument[P: Any val, Q: Any val] is TInArgument[P, Q]

trait val TMutual[A: Any val, B: Any val, D: Any val, E: Any val]
  fun f[X: A, Y: E](): U8 => 0
  fun f[X: A, Y: E](): U8 iftype A <: B and D <: E => 1

trait val Swapped[P: Any val, Q: Any val] is TMutual[P, Q, Q, P]

class val Mutual[P: Any val, Q: Any val] is Swapped[P, Q]

trait Shape
class Circle is Shape

trait val TAliased
  fun f[X: Any iso, Y: X](): U8 => 0
  fun f[X: Any iso, Y: X](): U8
    iftype X! <: Circle tag and Y <: Shape iso
  =>
    1

class val Aliased is TAliased

trait val TNoBody[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String

class val NoBody[P: Any val] is TNoBody[P]

trait val TTwoSets[P: Any val, A: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String => 1

class val TwoSets[P: Any val] is (TTwoSets[P, U8] & TTwoSets[P, U16])
  fun f[X: P](): U8 => 2
