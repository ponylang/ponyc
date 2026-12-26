// A call on an intersection has the types of the methods of all members that
// can take the type arguments. The compiler must generate the call with the
// types that it checked. In every intersection here, a member's method is
// partial or takes other arguments.
interface val HasName
  fun name(): String

interface val HasSize
  fun size(): USize

interface val HasBoth
  fun name(): String
  fun size(): USize

interface val HasNameAndLevel
  fun name(): String
  fun level(): USize

class val Value
  let _name: String

  new val create(name': String) => _name = name'
  fun name(): String => _name
  fun size(): USize => _name.size()
  fun level(): USize => 1

primitive OnlySize
  fun size(): USize => 0

// OnlySize can't be the type argument of NeedsName's methods, so the calls only
// have the types of the other two. Unrelated's are partial, but Selected's
// aren't, so the calls can't raise an error.
interface NeedsName
  fun partial[A: HasName val](): Any val
  fun argument[A: HasName val](n: (U8 | String)): Any val

interface Unrelated
  fun partial[A: HasSize val](): HasSize val ?
  fun argument[A: HasSize val](n: U8): HasSize val

interface Selected
  fun partial[A: Any val](): HasName val
  fun argument[A: Any val](n: (U8 | String)): HasName val

// The call's X is known only when the program is generated. The result is an X
// because of SelectedX. NeedsNameX and NeedsNameValue can't take OnlySize.
interface NeedsNameX[X: Any val]
  fun known[A: HasName val](): X

interface NeedsNameValue
  fun known[A: HasName val](): Value

interface UnrelatedKnown
  fun known[A: HasSize val](): Any val ?

interface SelectedX[X: Any val]
  fun known[A: Any val](): X

// The same, but only PathOther and PathLast can take OnlySize.
interface PathFirst
  fun path[A: HasName val](): Any val ?

interface PathNext
  fun path[A: HasName val](): HasName val ?

interface PathX[X: Any val]
  fun path[A: HasName val](): X

interface PathOther
  fun path[A: Any val](): HasSize val ?

interface PathLast
  fun path[A: Any val](): HasBoth val

// Every member of (Start & Group) can take the type argument. Only Last's
// method isn't partial, and that is enough.
interface Start
  fun grouped[A: Any val](): HasName val ?

interface First
  fun grouped[A: Any val](): HasSize val ?

interface Middle
  fun grouped[A: Any val](): HasNameAndLevel val ?

interface Last
  fun grouped[A: Any val](): HasBoth val

type Group is (First & Middle & Last)

class C
  new create() => None
  fun partial[A: Any val](): Value => Value("partial")
  fun argument[A: Any val](n: (U8 | String)): Value =>
    match n
    | let s: String => Value(s)
    | let u: U8 => Value("number")
    end
  fun known[A: Any val](): Value => Value("known")
  fun path[A: Any val](): Value => Value("path")
  fun grouped[A: Any val](): Value => Value("grouped")

class D
  new create() => None
  fun partial[A: Any val](): Value => Value("D")
  fun argument[A: Any val](n: (U8 | String)): Value => Value("D")
  fun known[A: Any val](): Value => Value("D")
  fun path[A: Any val](): Value => Value("D")
  fun grouped[A: Any val](): Value => Value("D")

actor Main
  new create(env: Env) =>
    // D keeps the calls from being resolved to C at compile time.
    env.out.print(partial(C))
    env.out.print(argument(C))
    env.out.print(known[HasName val](C).name())
    env.out.print(path[HasNameAndLevel val](C))
    env.out.print(grouped(C).string())
    env.out.print(partial(D))
    env.out.print(argument(D))
    env.out.print(known[HasName val](D).name())
    env.out.print(path[HasNameAndLevel val](D))
    env.out.print(grouped(D).string())

  fun partial(x: (NeedsName & Unrelated & Selected)): String =>
    x.partial[OnlySize]().name()

  fun argument(x: (NeedsName & Unrelated & Selected)): String =>
    x.argument[OnlySize]("argument").name()

  fun known[X: Any val](
    x: (NeedsNameX[X] & NeedsNameValue & UnrelatedKnown & SelectedX[X])): X
  =>
    x.known[OnlySize]()

  fun path[X: Any val](
    x: (PathFirst & PathNext & PathX[X] & PathOther & PathLast)): String
  =>
    x.path[OnlySize]().name()

  fun grouped(x: (Start & Group)): USize =>
    x.grouped[OnlySize]().size()
