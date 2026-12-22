// The receivers are intersections, and only one member's method can take Make
// val as its type argument: NeedsConcrete's and NeedsConcreteTag's need a
// concrete one. The call must not compile the body of Other's or OtherActor's
// method for Make val, because neither can be the receiver. A union of two
// types made from one generic class isn't concrete either. Expects "any
// argument" three times.
interface val Make
  new val create()

trait val Takes[X: Any val]
  fun f[A: X](): String

trait val NeedsConcrete
  fun f[A: Make val](): String =>
    A.create()
    "needs concrete"

class val Other is NeedsConcrete
  new val create() => None

class val Box[X: Any val]
  new val create() => None

trait val TakesAny
  fun f[A: Any val](): String

class val Both is (TakesAny & Takes[Make val] & NeedsConcrete)
  new val create() => None
  fun f[A: Any val](): String => "any argument"

trait tag TakesTag[X: Any val]
  be f[A: X](out: OutStream)

trait tag NeedsConcreteTag
  be f[A: Make val](out: OutStream) =>
    A.create()
    out.print("needs concrete")

actor OtherActor is NeedsConcreteTag

actor BothActor is (TakesTag[Make val] & NeedsConcreteTag)
  be f[A: Any val](out: OutStream) => out.print("any argument")

actor Main
  new create(env: Env) =>
    let other: NeedsConcrete = Other
    let both: (Takes[Make val] & NeedsConcrete) = Both
    env.out.print(both.f[Make val]())

    let both_any: (TakesAny & NeedsConcrete) = Both
    env.out.print(both_any.f[(Box[U8] | Box[U16])]())

    let other_actor: NeedsConcreteTag = OtherActor
    let both_actor: (TakesTag[Make val] & NeedsConcreteTag) = BothActor
    both_actor.f[Make val](env.out)
