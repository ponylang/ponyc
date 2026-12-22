// Each call is on an intersection with a member whose method can't take the
// type argument (U8 | None), and must run the method of Both, the receiver.
// Inside the generic functions, X can be any type. Once X is known, the
// signature of the member that can't take the type argument is the most
// specific one, but the call can't use it. Each call is made with the members
// in two orders. Expects "7" twelve times, "8", and then "ref", "val", "box"
// and "iso".
interface val Make
  new val create()

trait val AnyResult[X: Any val]
  fun f[A: Any val](x: U8): X
  fun g[A: Any val](): X

trait val NeedsConcreteX[X: Any val]
  fun f[A: Make val](x: U8): X
  fun g[A: Make val](): X

trait val NeedsConcrete
  fun f[A: Make val](x: U8): U8
  fun g[A: Make val](): U8 =>
    A.create()
    0

interface val HasString
  fun string(): String

class val NoString

trait val NeedsStringX[X: Any val]
  fun h[A: HasString val](x: U8): X

trait val NeedsString
  fun h[A: HasString val](x: U8): U8

trait val AnyResult2[X: Any val]
  fun h[A: Any val](x: U8): X

trait val Specialized[X: Any val]
  fun s[A: Make val](x: U8): (U8 | None)
  fun s[A: Make val](x: U8): U8 iftype X <: U8

trait val AnyArgument
  fun s[A: Any val](x: U8): (U8 | None)

trait val Other
  fun other(): U8

// Only calls on (Other & Nested[X]) use k: a call through another type would
// give Both the method that those calls need. AlsoNested keeps the calls from
// being resolved to Both at compile time.
trait val NestedConcreteX[X: Any val]
  fun k[A: Make val](x: U8): X

trait val NestedConcrete
  fun k[A: Make val](x: U8): U8

trait val NestedAny[X: Any val]
  fun k[A: Any val](x: U8): X

type Nested[X: Any val] is
  (NestedConcreteX[X] & NestedConcrete & NestedAny[X])

class val Both is
  ( AnyResult[(U8 | None)] & NeedsConcreteX[(U8 | None)] & NeedsConcrete
  & AnyResult2[(U8 | None)] & NeedsStringX[(U8 | None)] & NeedsString
  & Specialized[U8] & AnyArgument & Other
  & NestedConcreteX[(U8 | None)] & NestedConcrete & NestedAny[(U8 | None)] )
  new val create() => None
  fun f[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun g[A: Any val](): U8 => 7
  fun h[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun k[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun other(): U8 => 0
  fun s[A: Any val](x: (U8 | None)): U8 => add1(x)

  fun add1(x: (U8 | None)): U8 =>
    match x | let n: U8 => n + 1 else 0 end

class val AlsoNested is
  ( Other & NestedConcreteX[(U8 | None)] & NestedConcrete
  & NestedAny[(U8 | None)] )
  new val create() => None
  fun k[A: Any val](x: (U8 | None)): U8 => 8
  fun other(): U8 => 0

primitive Calls[X: Any val]
  fun f1(b: (NeedsConcreteX[X] & NeedsConcrete & AnyResult[X])): X =>
    b.f[(U8 | None)](6)
  fun f2(b: (AnyResult[X] & NeedsConcrete & NeedsConcreteX[X])): X =>
    b.f[(U8 | None)](6)
  fun g1(b: (NeedsConcreteX[X] & NeedsConcrete & AnyResult[X])): X =>
    b.g[(U8 | None)]()
  fun g2(b: (AnyResult[X] & NeedsConcrete & NeedsConcreteX[X])): X =>
    b.g[(U8 | None)]()
  fun h1(b: (NeedsStringX[X] & NeedsString & AnyResult2[X])): X =>
    b.h[NoString](6)
  fun h2(b: (AnyResult2[X] & NeedsString & NeedsStringX[X])): X =>
    b.h[NoString](6)
  fun s1(b: (Specialized[X] & AnyArgument)): (U8 | None) =>
    b.s[(U8 | None)](6)
  fun s2(b: (AnyArgument & Specialized[X])): (U8 | None) =>
    b.s[(U8 | None)](6)
  fun n1(b: ((NeedsConcreteX[X] & NeedsConcrete) & AnyResult[X])): X =>
    b.f[(U8 | None)](6)
  fun n2(b: (AnyResult[X] & (NeedsConcrete & NeedsConcreteX[X]))): X =>
    b.f[(U8 | None)](6)

  // The nested intersection is the only member with a method k.
  fun o1(b: (Other & Nested[X])): X => b.k[(U8 | None)](6)
  fun o2(b: (Nested[X] & Other)): X => b.k[(U8 | None)](6)

// The constraint of f depends on the receiver's capability.
class C

interface Accepts[Y: Any #any]
  fun tag accept(y: Y)

class Cell[Y: Any #any]
  new create() => None
  fun tag accept(y: Y) => None

trait FromThis[X: Any #any]
  fun f[A: Accepts[this->X] tag](a: A, name: String): String

trait FromThis2[X: Any #any]
  fun f[A: Accepts[this->X] tag](a: A, name: String): String

class Receiver is (FromThis[C ref] & FromThis2[C ref])
  new create() => None
  fun f[A: Accepts[this->C ref] tag](a: A, name: String): String => name

primitive Receivers
  fun r(x: (FromThis[C ref] & FromThis2[C ref])): String =>
    x.f[Cell[C ref] tag](Cell[C ref], "ref")

  fun v(x: (FromThis[C ref] val & FromThis2[C ref] val)): String =>
    x.f[Cell[C val] tag](Cell[C val], "val")

  fun b(x: (FromThis[C ref] box & FromThis2[C ref] box)): String =>
    x.f[Cell[C box] tag](Cell[C box], "box")

// An iso receiver is used as a ref for the call, so A's constraint in FromIso
// is Accepts[C ref] tag. NeedsCreate's f can't take that type.
interface tag Creatable
  new tag create()

trait FromIsoX[X: Any val]
  fun f[A: (Creatable & Accepts[this->C ref] tag)](name: String): X

trait NeedsCreate
  fun f[A: (Creatable & Accepts[this->C ref] tag)](name: String): String =>
    A.create()
    "needs create"

trait FromIso[X: Any val]
  fun f[A: Accepts[this->C ref] tag](name: String): X

class IsoReceiver is
  (FromIsoX[(String | None)] & NeedsCreate & FromIso[(String | None)])
  new create() => None
  fun f[A: Accepts[this->C ref] tag](name: String): String => name

primitive IsoCalls[X: Any val]
  fun i(x: (FromIsoX[X] iso & NeedsCreate iso & FromIso[X] iso)): X =>
    x.f[Accepts[C ref] tag]("iso")

actor Main
  new create(env: Env) =>
    let both = Both
    let results: Array[(U8 | None)] =
      [ Calls[(U8 | None)].f1(both); Calls[(U8 | None)].f2(both)
        Calls[(U8 | None)].g1(both); Calls[(U8 | None)].g2(both)
        Calls[(U8 | None)].h1(both); Calls[(U8 | None)].h2(both)
        Calls[U8].s1(both); Calls[U8].s2(both)
        Calls[(U8 | None)].n1(both); Calls[(U8 | None)].n2(both)
        Calls[(U8 | None)].o1(both); Calls[(U8 | None)].o2(both)
        Calls[(U8 | None)].o1(AlsoNested) ]

    for result in results.values() do
      env.out.print(match result | let n: U8 => n.string() else "none" end)
    end

    let receiver = Receiver
    env.out.print(Receivers.r(receiver))
    env.out.print(Receivers.v(recover val Receiver end))
    env.out.print(Receivers.b(receiver))

    match IsoCalls[(String | None)].i(recover iso IsoReceiver end)
    | let name: String => env.out.print(name)
    | None => env.out.print("none")
    end
