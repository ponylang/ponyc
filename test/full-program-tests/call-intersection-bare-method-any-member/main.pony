// A call on an intersection can be checked against any member's bare method.
// The object's own method runs, whichever member comes first.
trait val Special

class val P1 is Special
  new val create() => None

class val P2
  new val create() => None

type Both is (Wide & Narrow)

interface Wide
  fun @wide(a: (U32 | None)): (U32 | None)
  fun @generic[T: P1](a: (U32 | None)): (U32 | None)
  fun @tuple(a: (U32, (U32 | None))): (U32, (U32 | None))
  fun @none(a: (U32 | None), log: Array[U32] ref): None
  fun @named[T: P1](first: U32): U32
  fun @maybe(a: U32): None
  fun @narrowed[T: Any val](a: U32): (U32 | None)

interface Narrow
  fun @wide(a: U32): U32
  fun @generic[T: P2](a: U32): U32
  fun @tuple(a: (U32, U32)): (U32, U32)
  fun @none(a: U32, log: Array[U32] ref): None
  fun @named[T: P2](second: U32): U32
  fun @maybe(a: U32): (U32 | None)
  fun @narrowed[T: Special](a: U32): (U32 | String)

interface Constructable
  new ref create()

trait Other

class Object is Other
  new create() => None

  fun @wide(a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 1
    else
      0
    end

  fun @generic[T: Any val](a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 2
    else
      0
    end

  fun @tuple(a: (U32, (U32 | None))): (U32, U32) =>
    match a._2
    | let n: U32 => (n, a._1)
    else
      (0, a._1)
    end

  fun @none(a: (U32 | None), log: Array[U32] ref): None =>
    match a
    | let n: U32 => log.push(n)
    else
      log.push(0)
    end

  fun @named[T: Any val](first: U32): U32 =>
    first

  fun @maybe(a: U32): None =>
    None

  fun @narrowed[T: Any val](a: U32): U32 =>
    a + 3

class OnlyNarrow
  new create() => None
  fun @wide(a: U32): U32 => a + 100
  fun @generic[T: P2](a: U32): U32 => a + 200
  fun @tuple(a: (U32, U32)): (U32, U32) => a
  fun @none(a: U32, log: Array[U32] ref): None => log.push(a)
  fun @named[T: P2](second: U32): U32 => second
  fun @maybe(a: U32): U32 => a
  fun @narrowed[T: Any val](a: U32): U32 => a

primitive Check
  fun narrow[X: Narrow ref](x: X): String =>
    (let a, let b) = x.tuple((3, 4))
    let log = Array[U32]
    x.none(6, log)
    " ".join([
      x.wide(10).string()
      x.generic[P2](20).string()
      a.string()
      b.string()
      _string(x.maybe(1))
      " ".join(log.values())
    ].values())

  fun wide[X: Wide ref](x: X): String =>
    (let a, let b) = x.tuple((3, None))
    let log = Array[U32]
    x.none(None, log)
    x.maybe(1)
    " ".join([
      _string(x.wide(None))
      _string(x.generic[P1](20))
      a.string()
      _string(b)
      " ".join(log.values())
    ].values())

  fun direct(x: (Wide & Narrow), y: (Narrow & Wide)): String =>
    " ".join([
      _string(x.generic[P1](1))
      _string(x.generic[P2](2))
      _string(y.generic[P1](3))
      _string(y.generic[P2](4))
    ].values())

  fun passed_on[T: P2](x: Both): U32 =>
    x.generic[T](5)

  fun named(x: (Wide & Narrow), y: (Narrow & Wide)): String =>
    " ".join([
      x.named[P1](where first = 1)
      x.named[P2](where second = 2)
      y.named[P1](where first = 3)
      y.named[P2](where second = 4)
    ].values())

  fun partial[X: (Wide ref & Narrow ref & Constructable ref)](): String =>
    let outside = X~generic[P2]()
    let inside =
      iftype X <: Other then
        X~generic[P2]()
      else
        X~generic[P2]()
      end
    " ".join([_string(outside(1)); _string(inside(2))].values())

  // Inside the iftype, both members' methods can take A. The partial
  // application is defined outside it, where only Wide's can.
  fun narrowed[X: (Narrow ref & Wide ref & Constructable ref), A: Any val](
    x: X)
    : String
  =>
    let one =
      iftype A <: Special then
        X~narrowed[A]()(1)
      end
    let both =
      iftype X <: Other then
        iftype A <: Special then
          X~narrowed[A]()(2)
        end
      end
    let on_value =
      iftype A <: Special then
        x~narrowed[A]()(3)
      end
    " ".join([_string(one); _string(both); _string(on_value)].values())

  fun in_union(x: ((Wide & Narrow) | OnlyNarrow)): U32 =>
    x.wide(5)

  fun in_union_of_alias(x: (Both | OnlyNarrow)): U32 =>
    x.wide(6)

  fun _string(a: (U32 | None)): String =>
    match a
    | let n: U32 => n.string()
    else
      "None"
    end

// Only the union's method can take a type argument that isn't concrete, and
// its members' methods differ.
interface val Make
  new val create()

class val Made is Make
  new val create() => None

interface OrNone
  fun @m[T: Any val](a: (U32 | None)): (U32 | None)

interface JustNumber
  fun @m[T: Any val](a: U32): U32

interface NeedsConcrete
  fun @m[T: Make](a: U32): U32
  fun other() => None

class First
  new create() => None
  fun other() => None
  fun @m[T: Any val](a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 1
    else
      0
    end

class Second
  new create() => None
  fun other() => None
  fun @m[T: Any val](a: U32): U32 => a + 10

type EitherUnion is ((OrNone ref & JustNumber ref) | Second ref)

primitive NotConcrete
  fun union_last[Z: (NeedsConcrete ref & EitherUnion)](x: Z): U32 =>
    x.m[Make](1)

  fun union_first[Z: (EitherUnion & NeedsConcrete ref)](x: Z): U32 =>
    x.m[Make](2)

  fun written(x: EitherUnion): U32 =>
    x.m[P2](3)

// The first member's method has a body, and that body isn't valid for a type
// argument that only the second member's method can take. No object has it.
interface val Named
  fun name(): String

class val NoName
  new val create() => None

trait WithBody
  fun @length[T: Named](a: T): U32 => a.name().size().u32()

trait WithoutBody
  fun @length[T: Any val](a: T): (U32 | None)

class OwnBody is (WithBody & WithoutBody)
  new create() => None
  fun @length[T: Any val](a: T): U32 => 9

primitive DefaultBody
  fun direct(x: (WithBody & WithoutBody)): String =>
    _string(x.length[NoName](NoName))

  fun in_generic[X: WithoutBody ref](x: X): String =>
    _string(x.length[NoName](NoName))

  fun _string(a: (U32 | None)): String =>
    match a
    | let n: U32 => n.string()
    | None => "None"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Check.narrow[(Wide & Narrow)](Object))
    env.out.print(Check.narrow[(Narrow & Wide)](Object))
    env.out.print(Check.wide[(Wide & Narrow)](Object))
    env.out.print(Check.wide[(Narrow & Wide)](Object))
    env.out.print(Check.direct(Object, Object))
    env.out.print(Check.named(Object, Object))
    env.out.print(Check.partial[Object]())
    env.out.print(Check.narrowed[Object, P1](Object))
    env.out.print(Check.passed_on[P2](Object).string())
    env.out.print(Check.in_union_of_alias(Object).string())
    env.out.print(Check.in_union_of_alias(OnlyNarrow).string())
    env.out.print(Check.in_union(Object).string())
    env.out.print(Check.in_union(OnlyNarrow).string())
    env.out.print(NotConcrete.union_last[First](First).string())
    env.out.print(NotConcrete.union_last[Second](Second).string())
    env.out.print(NotConcrete.union_first[First](First).string())
    env.out.print(NotConcrete.union_first[Second](Second).string())
    env.out.print(NotConcrete.written(First).string())
    env.out.print(NotConcrete.written(Second).string())
    env.out.print(DefaultBody.direct(OwnBody))
    env.out.print(DefaultBody.in_generic[(WithBody & WithoutBody)](OwnBody))
    env.out.print(DefaultBody.in_generic[(WithoutBody & WithBody)](OwnBody))
