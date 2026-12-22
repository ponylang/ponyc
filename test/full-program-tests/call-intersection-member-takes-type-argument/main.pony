// A generic call on an intersection uses the method of a member that can take
// the type arguments. In most of these calls, that isn't the first member.
use @printf[I32](fmt: Pointer[U8] tag, ...)

interface val Make
  new val create()

class val Made is Make
  new val create() => None

interface NeedsMade
  fun ref f[A: Make val](): (U8 | String)
  fun box one() => None

interface TakesAny[B: Any val]
  fun ref f[A: B](): (U8 | None)
  fun box two() => None

interface Other
  fun box three() => None

type Alias is (NeedsMade & TakesAny[Make val])
type NeedsMadeAndOther is (NeedsMade & Other)

class Impl
  new create() => None
  fun ref f[A: Any val](): U8 => 1
  fun box one() => None
  fun box two() => None
  fun box three() => None

primitive Order
  // Each result type is that of the method that the call uses.
  fun first(x: (NeedsMade & TakesAny[Make val])): (U8 | None) =>
    x.f[Make val]()

  // In the next two, the first member's method can take the type argument.
  fun last(x: (TakesAny[Make val] & NeedsMade)): (U8 | None) =>
    x.f[Make val]()

  fun both(x: (NeedsMade & TakesAny[Make val])): (U8 | String) =>
    x.f[Made]()

  fun alias(x: Alias): (U8 | None) => x.f[Make val]()

  fun nested(x: (NeedsMadeAndOther & TakesAny[Make val])): (U8 | None) =>
    x.f[Make val]()

interface TakesMade
  fun ref f[A: Made](): (U8 | String)
  fun box one() => None

interface NeedsMadeToo
  fun ref f[A: Make val](): (U8 | String)
  fun box three() => None

type MadeOrAny is (TakesMade & TakesAny[Make val])

primitive Nested
  // The first member of the nested intersection can't take the type argument,
  // and its second one can.
  fun apply(x: (MadeOrAny & NeedsMadeToo)): (U8 | None) => x.f[Make val]()

interface Inferred
  fun ref f[T: Any val](x: T): U8
  fun box one() => None

interface InferredOrDefault
  fun ref f[T: Any val = String](x: Any val): U8 ?
  fun box two() => None

class InferredImpl
  new create() => None
  fun ref f[T: Any val](x: Any val): U8 => 10
  fun box one() => None
  fun box two() => None

primitive InferredTypeArgument
  // The type argument is the one inferred for the first member's method, so
  // the call uses that method, which can't raise an error. The second one's
  // default doesn't count.
  fun apply(x: (Inferred & InferredOrDefault)): U8 => x.f(U8(1))

class Pool[T: Make val] is Stringable
  new val create() => None
  fun string(): String iso^ =>
    let made: Any val = T.create()
    if made is None then "none".clone() else "pool".clone() end

  fun size(): U8 =>
    let made: Any val = T.create()
    if made is None then 1 else 2 end

interface HasSize
  fun size(): U8

primitive Three
  fun size(): U8 => 3

class Wrap[A: Stringable val] is Stringable
  let _a: A
  new create(a: A) => _a = a
  fun string(): String iso^ => (_a.string() + "").clone()

// A recursive alias.
type Link[T: Make val] is Chain[T, (Link[T] | None)] val

class Chain[T: Make val, A: (Stringable val | None)] is Stringable
  let _next: A
  new val create(next: A) => _next = next
  fun string(): String iso^ =>
    let made: Any val = T.create()
    if made is None then "none".clone() else "chain".clone() end

interface TakesPool
  fun ref f[T: Make val](x: (Pool[T] | Pool[Pool[T] val] |
    Wrap[Pool[T] val] | Wrap[(None | Pool[T] val)] | Wrap[Link[T]] |
    None)): U8
  fun box one() => None

interface TakesNone
  fun ref f[T: Any val](x: None): (U8 | None)
  fun box two() => None

class PoolImpl
  new create() => None
  fun ref f[T: Any val](x: (Any box | None)): U8 => 11
  fun box one() => None
  fun box two() => None

primitive ClassThatNeedsConcrete
  // TakesPool's method has Pool[Make val] in its signature. Pool calls
  // a constructor on its type argument, and Make has no body for one. The use
  // of Stringable makes the program need the string method of its subtypes.
  fun first(x: (TakesPool & TakesNone)): Stringable =>
    x.f[Make val](None)

  fun last(x: (TakesNone & TakesPool)): Stringable =>
    x.f[Make val](None)

  fun then_size(x: (TakesPool & TakesNone)): U8 =>
    x.f[Make val](None)
    let sized: HasSize val = Three
    sized.size()

primitive References
  fun chain(x: Alias): Alias => x.>f[Make val]()

  fun partial_application(x: Alias): (U8 | None) =>
    let g = x~f[Make val]()
    g()

  // The next two only have to compile. The format doesn't print the address.
  fun address(x: Alias): Bool =>
    @printf("".cstring(), addressof x.f[Make val]) == 0

  // The first member's method can raise an error, and that isn't allowed here.
  fun address_of_total(x: (NeedsMadeError & TakesTotal)): Bool =>
    @printf("".cstring(), addressof x.f[Make val]) == 0

  fun in_iftype[X: Any ref](x: X): (U8 | None) =>
    iftype X <: Alias then x.f[Make val]() else None end

interface NeedsMadeBox
  fun box f[A: Make val](): (U8 | String)
  fun box one() => None

interface TakesAnyBox
  fun box f[A: Any val](): (U8 | None)
  fun box two() => None

primitive ThroughTypeParameter
  fun apply[X: (NeedsMadeBox box & TakesAnyBox box)](x: X)
    : (U8 | None)
  =>
    x.f[Make val]()

class ThroughField[X: (NeedsMadeBox box & TakesAnyBox box)]
  // The type of the field in this method is a view of X through `this`.
  let _x: X
  new create(x: X) => _x = consume x
  fun box apply(): (U8 | None) => _x.f[Make val]()

primitive PartialApplicationOnBox
  fun apply(x: (NeedsMadeBox box & TakesAnyBox box)): (U8 | None) =>
    let g = x~f[Make val]()
    g()

class BoxImpl
  new create() => None
  fun box f[A: Any val](): U8 => 2
  fun box one() => None
  fun box two() => None

interface NeedsMadeConstructor
  new ref make[A: Make val](x: (U8 | None))
  fun box one(): U8

interface TakesAnyConstructor
  new ref make[A: Any val](x: U8)
  fun box two(): U8

class ConstructorImpl
  let _x: U8
  new create() => _x = 0
  new ref make[A: Any val](x: (U8 | None)) => _x = try x as U8 else 0 end
  fun box one(): U8 => _x
  fun box two(): U8 => _x + 1

primitive Constructor
  fun apply[X: (NeedsMadeConstructor ref & TakesAnyConstructor ref)](): X^ =>
    X.make[Make val](1)

interface MostSpecific
  fun ref f[A: Any val](): (U8 | None)
  fun box three() => None

interface LessSpecific
  fun ref f[A: Any val](): (U8 | None | String)
  fun box two() => None

primitive Best
  // Both of the last two members' methods can take the type argument. The call
  // uses the one that is a subtype of the other.
  fun last(x: (NeedsMade & LessSpecific & MostSpecific)): (U8 | None) =>
    x.f[Make val]()

  fun middle(x: (NeedsMade & MostSpecific & LessSpecific)): (U8 | None) =>
    x.f[Make val]()

interface ViewNeedsMade
  fun box f[A: Make val](): (U8 | String box)
  fun box one() => None

interface View[B: Any #read]
  fun box f[A: Any val](): (this->B | None)
  fun box g[A: (Pair[this->B] box | None)](): (U8 | None)
  fun box two() => None

interface ViewNeedsNone
  fun box g[A: None](): (U8 | String)
  fun box three() => None

class Pair[B: Any #read]

class ViewImpl
  let _s: String ref = String
  new create() => None
  fun box f[A: Any val](): this->String ref => _s
  fun box g[A: Any #any](): U8 => 7
  fun box one() => None
  fun box two() => None
  fun box three() => None

primitive ViewThroughTypeParameter
  // `this` in the method's result is the type parameter.
  fun result[X: (ViewNeedsMade #read & View[String ref] #read)](x: X)
    : (X->String ref | None)
  =>
    x.f[Make val]()

  // `this` in the method's constraint is the type parameter.
  fun constraint[X: (ViewNeedsNone #read & View[String ref] #read)](x: X)
    : (U8 | None)
  =>
    x.g[Pair[X->String ref] box]()

interface NeedsMadeDefault
  fun ref f[A: Make val, B: Any val = String](): (U8 | String)
  fun box one() => None

interface TakesAnyDefault
  fun ref f[A: Any val, B: Any val = String](): (U8 | None)
  fun box two() => None

class DefaultImpl
  new create() => None
  fun ref f[A: Any val, B: Any val = String](): U8 => 3
  fun box one() => None
  fun box two() => None

interface NoDefault
  fun ref f[A: Any val, B: Any val](): U8 ?
  fun box three() => None

interface DefaultMade
  fun ref f[A: Any val, B: Any val = Made](): (U8 | None)
  fun box four() => None

class DefaultMadeImpl
  new create() => None
  fun ref f[A: Any val, B: Any val = Made](): U8 => 8
  fun box three() => None
  fun box four() => None

primitive Default
  // The call writes only the first type argument.
  fun apply(x: (NeedsMadeDefault & TakesAnyDefault)): (U8 | None) =>
    x.f[Make val]()

  // The first member's method has no default for the second type argument.
  fun other(x: (NoDefault & DefaultMade)): (U8 | None) =>
    x.f[Make val]()

interface NeedsMadePartial
  fun ref f[A: Make val](): U8
  fun box one() => None

interface TakesAnyPartial
  fun ref f[A: Any val](): U8 ?
  fun box two() => None

class PartialImpl
  new create() => None
  fun ref f[A: Any val](): U8 => 4
  fun box one() => None
  fun box two() => None

primitive Partial
  // The method that the call uses can raise an error, and the first can't.
  fun apply(x: (NeedsMadePartial & TakesAnyPartial)): U8 =>
    try x.f[Make val]()? else 0 end

  // The first can, and the method that the call uses can't.
  fun total(x: (NeedsMadeError & TakesTotal)): (U8 | None) => x.f[Make val]()

  fun application(x: (NeedsMadeError & TakesTotal)): (U8 | None) =>
    let g = x~f[Make val]()
    g()

interface NeedsMadeError
  fun ref f[A: Make val](): (U8 | String) ?
  fun box one() => None

interface TakesTotal
  fun ref f[A: Any val](): (U8 | None)
  fun box two() => None

interface NeedsMadeCapability
  fun box f[A: Make val](): U8
  fun box one() => None

interface TakesAnyCapability
  fun ref f[A: Any val](): (U8 | None)
  fun box two() => None

class CapabilityOfApply
  new create() => None
  fun box f[A: Any val](): U8 => 9
  fun box one() => None
  fun box two() => None

primitive PartialApplicationCapability
  // The method that the call uses needs a ref receiver, and the first doesn't.
  fun apply(x: (NeedsMadeCapability & TakesAnyCapability)): (U8 | None) =>
    let g = x~f[Make val]()
    g()

interface NeedsMadeApply
  fun ref apply[A: Make val](): (U8 | String)
  fun box one() => None

interface TakesAnyApply
  fun ref apply[A: Any val](): (U8 | None)
  fun box two() => None

class ApplyImpl
  new create() => None
  fun ref apply[A: Any val](): U8 => 5
  fun box one() => None
  fun box two() => None

primitive Apply
  fun apply(x: (NeedsMadeApply & TakesAnyApply)): (U8 | None) =>
    x[Make val]()

interface tag NeedsMadeBehavior
  be f[A: Make val](out: (OutStream | None))
  be one() => None

interface tag TakesAnyBehavior
  be f[A: Any val](out: OutStream)
  be two() => None

actor BehaviorImpl
  be f[A: Any val](out: (OutStream | None)) =>
    try (out as OutStream).print("behavior") end
  be one() => None
  be two() => None

interface WantsMade
  fun box f[A: Made](x: U8): U8
  fun box one() => None

interface WantsString
  fun ref f[A: String](x: U8): (U8 | None)
  fun box two() => None

interface WantsStringBox
  fun box f[A: String](x: (U8 | None)): (U8 | String)
  fun box three() => None

class CapabilityImpl
  new create() => None
  fun box f[A: Any val](x: (U8 | None)): U8 => 6
  fun box one() => None
  fun box two() => None
  fun box three() => None

primitive Capability
  // The first member's method can't take the type argument, and the receiver
  // can't call the second one's.
  fun apply(x: (WantsMade box & WantsString box & WantsStringBox box))
    : (U8 | String)
  =>
    x.f[String](None)

actor Main
  new create(env: Env) =>
    env.out.print("first: " + Order.first(Impl).string())
    env.out.print("last: " + Order.last(Impl).string())
    env.out.print("both: " + Order.both(Impl).string())
    env.out.print("alias: " + Order.alias(Impl).string())
    env.out.print("nested: " + Order.nested(Impl).string())
    env.out.print("nested alias: " + Nested(Impl).string())
    env.out.print("inferred: " + InferredTypeArgument(InferredImpl).string())
    env.out.print("class that needs a concrete type argument: " +
      ClassThatNeedsConcrete.first(PoolImpl).string() + " " +
      ClassThatNeedsConcrete.last(PoolImpl).string() + " " +
      ClassThatNeedsConcrete.then_size(PoolImpl).string() + " " +
      Wrap[Pool[Made] val](Pool[Made]).string() + " " +
      Wrap[Link[Made]](Chain[Made, (Link[Made] | None)](None)).string())
    env.out.print("chain: " + References.chain(Impl).f[Make val]().string())
    env.out.print("partial application: " +
      References.partial_application(Impl).string())
    env.out.print("address: " + References.address(Impl).string() + " " +
      References.address_of_total(PartialImpl).string())
    env.out.print("iftype: " + References.in_iftype[Impl](Impl).string())
    env.out.print("type parameter: " +
      ThroughTypeParameter[BoxImpl box](BoxImpl).string())
    env.out.print("type parameter of field: " +
      ThroughField[BoxImpl box](BoxImpl)().string())
    env.out.print("partial application on box: " +
      PartialApplicationOnBox(BoxImpl).string())
    env.out.print("constructor: " +
      Constructor[ConstructorImpl ref]().two().string())
    env.out.print("best: " + Best.last(Impl).string() + " " +
      Best.middle(Impl).string())
    env.out.print("view: " +
      match ViewThroughTypeParameter.result[ViewImpl ref](ViewImpl)
      | let s: String ref => s.size().string()
      | None => "none"
      end + " " +
      ViewThroughTypeParameter.constraint[ViewImpl ref](ViewImpl).string())
    env.out.print("default: " + Default(DefaultImpl).string() + " " +
      Default.other(DefaultMadeImpl).string())
    env.out.print("partial application capability: " +
      PartialApplicationCapability(CapabilityOfApply).string())
    env.out.print("partial: " + Partial(PartialImpl).string())
    env.out.print("total: " + Partial.total(PartialImpl).string() + " " +
      Partial.application(PartialImpl).string())
    env.out.print("apply: " + Apply(ApplyImpl).string())
    env.out.print("capability: " + Capability(CapabilityImpl).string())
    let b: (NeedsMadeBehavior & TakesAnyBehavior) = BehaviorImpl
    b.f[Make val](env.out)
