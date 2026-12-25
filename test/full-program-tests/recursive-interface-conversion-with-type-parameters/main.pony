// Each conversion here is accepted for type parameters. The compiler checks it
// again for the types the program uses, and the calls crash or print a wrong
// line if the two checks give different answers.

interface val Bounded[Q: Any val, R: Any val]
  fun first[X: Q](): Bounded[X, R]
  fun swap(): Bounded[R, Q]
  fun name(): String

class val BoundedImpl[Q: Any val, R: Any val]
  new val create() => None
  fun first[X: Q](): BoundedImpl[X, R] => BoundedImpl[X, R]
  fun swap(): BoundedImpl[R, Q] => BoundedImpl[R, Q]
  fun name(): String => "bounded"

primitive MakeBounded[B: Any val, A: B]
  fun apply(): Bounded[A, B] => BoundedImpl[A, B]

interface val Replace[Q: Any val, R: Any val]
  fun first[X: Any val](): Replace[X, R]
  fun second[X: R](): Replace[Q, X]
  fun name(): String

class val ReplaceImpl[Q: Any val, R: Any val]
  new val create() => None
  fun first[X: Any val](): ReplaceImpl[X, R] => ReplaceImpl[X, R]
  fun second[X: R](): ReplaceImpl[Q, X] => ReplaceImpl[Q, X]
  fun name(): String => "replace"

interface val Chain[Q: Any val, R: Any val]
  fun next[X: Q, Y: X](): Chain[Y, Q]
  fun name(): String

class val ChainImpl[Q: Any val, R: Any val]
  new val create() => None
  fun next[X: Q, Y: X](): ChainImpl[Y, Q] => ChainImpl[Y, Q]
  fun name(): String => "chain"

interface val Own[Q: Any val, R: Any val]
  fun next[Y: Q](): Own[Array[R] val, Y] =>
    let inner: Own[R, Y] = OwnImpl[R, Y]
    inner.name()
    OwnImpl[Array[R] val, Y]
  fun name(): String

class val OwnImpl[Q: Any val, R: Any val]
  new val create() => None
  fun next[Y: Q](): OwnImpl[Array[R] val, Y] => OwnImpl[Array[R] val, Y]
  fun name(): String => "own"

class val OwnDefault is Own[U8, U16]
  fun name(): String => "own default"

// The bound of X names the second type argument, which is an earlier X from the
// third call on. So the bounds grow for a few steps before they stay the same.
interface val Holder[A]
  fun held(): (A | None)

primitive Nothing
  fun held(): None => None

interface val Hold[Q: Any val, R: Any val]
  fun hold[X: Holder[R] val](x: X): Hold[X, Q]
  fun name(): String

class val HoldImpl[Q: Any val, R: Any val]
  new val create() => None
  fun hold[X: Holder[R] val](x: X): HoldImpl[X, Q] => HoldImpl[X, Q]
  fun name(): String => "hold"

primitive MakeHold[A: Any val, B: Any val]
  fun apply(): Hold[A, B] => HoldImpl[A, B]

// The number of checks for a type argument that is a large union must not change
// the answer.
interface val Wide[Q: Any val, R: Any val, S: Any val]
  fun a(q: Q, r: R, s: S): (Q, R, S)
  fun b(q: Q, r: R, s: S): (Q, R, S)
  fun c(q: Q, r: R, s: S): (Q, R, S)
  fun d(q: Q, r: R, s: S): (Q, R, S)
  fun e(q: Q, r: R, s: S): (Q, R, S)
  fun hold[X: Holder[Q] val](): Wide[X, R, S]
  fun any(): Wide[Any val, R, S]
  fun name(): String

class val WideImpl[Q: Any val, R: Any val, S: Any val]
  new val create() => None
  fun a(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun b(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun c(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun d(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun e(q: Q, r: R, s: S): (Q, R, S) => (q, r, s)
  fun hold[X: Holder[Q] val](): WideImpl[X, R, S] => WideImpl[X, R, S]
  fun any(): WideImpl[Any val, R, S] => WideImpl[Any val, R, S]
  fun name(): String => "wide"

primitive MakeWide[A: Any val, B: Any val, C: Any val]
  fun apply(): Wide[A, B, C] => WideImpl[A, B, C]

// For Deep0, each name of a type parameter in Turn becomes a type with a method
// that returns another Turn. So one check has the steps of all of them.
interface val HasTurn
  fun turn(): (Turn[Deep1, Flat, Flat, Deep1, Flat]
    | Turn[Deep2, Flat, Flat, Deep2, Flat] | Turn[Flat, Flat, Flat, Flat, Flat])

interface val Turn[A: HasTurn, B: HasTurn, C: HasTurn, D: HasTurn, E: HasTurn]
  fun next[V: A, W: B, X: C, Y: D, Z: E](): Turn[W, X, V, Z, Y]
  fun any(): (HasTurn | None)
  fun name(): String

class val TurnImpl[
  A: HasTurn,
  B: HasTurn,
  C: HasTurn,
  D: HasTurn,
  E: HasTurn]
  new val create() => None
  fun next[V: A, W: B, X: C, Y: D, Z: E](): TurnImpl[W, X, V, Z, Y] =>
    TurnImpl[W, X, V, Z, Y]
  fun any(): (A | B | C | D | E | None) => None
  fun name(): String => "turn"

primitive Deep0
  fun turn(): TurnImpl[Deep1, Flat, Flat, Deep1, Flat] =>
    TurnImpl[Deep1, Flat, Flat, Deep1, Flat]

primitive Deep1
  fun turn(): TurnImpl[Deep2, Flat, Flat, Deep2, Flat] =>
    TurnImpl[Deep2, Flat, Flat, Deep2, Flat]

primitive Deep2
  fun turn(): TurnImpl[Flat, Flat, Flat, Flat, Flat] =>
    TurnImpl[Flat, Flat, Flat, Flat, Flat]

primitive Flat
  fun turn(): TurnImpl[Flat, Flat, Flat, Flat, Flat] =>
    TurnImpl[Flat, Flat, Flat, Flat, Flat]

primitive MakeTurn[Y: HasTurn]
  fun apply(): Turn[Y, Flat, Flat, Y, Flat] => TurnImpl[Y, Flat, Flat, Y, Flat]

actor Main
  new create(env: Env) =>
    env.out.print(MakeBounded[Stringable val, String]().swap().swap()
      .first[String]().name())
    let replace: Replace[String, Any val] = ReplaceImpl[String, Any val]
    env.out.print(replace.second[U8]().first[U16]().first[U16]().name())
    let chain: Chain[Stringable val, U8] = ChainImpl[Stringable val, U8]
    env.out.print(chain.next[Stringable val, String]().next[String, String]()
      .name())
    env.out.print(OwnDefault.next[U8]().name())
    env.out.print(MakeHold[Nothing, Nothing]().hold[Nothing](Nothing)
      .hold[Nothing](Nothing).hold[Nothing](Nothing).name())
    let hold: Hold[Nothing, U8] = HoldImpl[Nothing, U8]
    env.out.print(hold.hold[Nothing](Nothing).hold[Nothing](Nothing).name())
    let any: Any val = HoldImpl[U8, Nothing]

    match any
    | let h: Hold[U8, Nothing] => env.out.print("matched " + h.name())
    else
      env.out.print("no match")
    end

    env.out.print(MakeWide[Number, (Number | None), (Number | String)]().any()
      .name())
    let wide: Wide[Number, (Number | None), (Number | String)] =
      WideImpl[Number, (Number | None), (Number | String)]
    env.out.print(wide.any().name())
    let any_wide: Any val =
      WideImpl[Number, (Number | None), (Number | String)]

    match any_wide
    | let w: Wide[Number, (Number | None), (Number | String)] =>
      env.out.print("matched " + w.name())
    else
      env.out.print("no match")
    end

    env.out.print(MakeTurn[Deep0]().name())
