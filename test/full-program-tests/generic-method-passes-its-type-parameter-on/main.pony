// The type parameter of a method is bounded by a type parameter of its type or
// by another one of the method. The class declares a result type that is
// narrower than the one of its supertype, and that is right only because of the
// bound.

trait val Narrows[P: Any val]
  fun narrow[X: P](x: X): P

primitive ReturnsItsArgument[P: Any val] is Narrows[P]
  fun narrow[X: P](x: X): X => x

trait val WithGuard[P: Any #any]
  fun maybe[X: P](x: X): (P | None) => None
  fun maybe[X: P](x: X): (P | None) iftype P <: U8 => None

trait val InheritsGuard[P: Any #any] is WithGuard[P]

primitive ReplacesGuarded[P: Any #any] is InheritsGuard[P]
  fun maybe[X: P](x: X): (X | None) iftype P <: U8 => x

interface val Steps[Q: Any val]
  fun step[Z: Any val, Y: Z](y: Y): (Z, Steps[Z])

class val ReturnsNarrower[Q: Any val]
  new val create() => None

  fun step[Z: Any val, Y: Z](y: Y): (Y, ReturnsNarrower[Z]) =>
    (y, ReturnsNarrower[Z])

interface val Keeps[R: Any val]
  fun step[Z: Any val](z: Z): (Z, Keeps[Z])

// The third call of step returns the argument of the first one, so a First
// isn't a Keeps[U8].
class val Third[R: Any val, Q: Any val]
  let _r: R

  new val create(r: R) =>
    _r = r

  fun step[Z: Any val](z: Z): (R, Same[Z]) => (_r, Same[Z])

class val Second[R: Any val]
  let _r: R

  new val create(r: R) =>
    _r = r

  fun step[Z: Any val](z: Z): (Z, Third[R, Z]) => (z, Third[R, Z](_r))

class val First
  new val create() => None
  fun step[Z: Any val](z: Z): (Z, Second[Z]) => (z, Second[Z](z))

class val Same[R: Any val]
  new val create() => None
  fun step[Z: Any val](z: Z): (Z, Same[Z]) => (z, Same[Z])

actor Main
  new create(env: Env) =>
    let narrows: Narrows[Stringable val] = ReturnsItsArgument[Stringable val]
    env.out.print(narrows.narrow[U8](1).string())

    let guarded: WithGuard[U8] = ReplacesGuarded[U8]
    env.out.print(guarded.maybe[U8](2).string())
    let not_guarded: WithGuard[U16] = ReplacesGuarded[U16]
    env.out.print(not_guarded.maybe[U16](3).string())

    let steps: Steps[U8] = ReturnsNarrower[U8]
    (let hello, let next) = steps.step[String, String]("hello")
    (let four, _) = next.step[U64, U64](4)
    env.out.print(hello + " " + four.string())

    keeps(env, "First", First)
    keeps(env, "Same", Same[U8])

  fun keeps(env: Env, name: String, value: Any val) =>
    match value
    | let k: Keeps[U8] =>
      (let five, _) = k.step[String]("a")._2.step[U8](5)
      env.out.print(name + " is a Keeps " + five.string())
    else
      env.out.print(name + " isn't a Keeps")
    end
