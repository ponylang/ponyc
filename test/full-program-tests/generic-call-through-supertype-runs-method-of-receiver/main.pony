// None of these calls is on an intersection, so ponyc has no reason to check
// the type argument against the constraint of the receiver's method after type
// checking. The check would fail for some of them. The receiver's method has to
// run.
class val Wrap[X: #any*]
  new val create() => None

interface Source
  fun ref get(): String iso^

class Maker[X: #any*]
  let _make: {(): X} val

  new create(make: {(): X} val) =>
    _make = make

  fun ref get(): X => _make()

interface val TakesSource
  fun f[A: Source ref](a: A): String

class val SourceReceiver
  new val create() => None
  fun f[A: Source ref](a: A): String => a.get()

primitive EphemeralInMember
  fun apply(): String =>
    let t: TakesSource = SourceReceiver
    t.f[Maker[String iso^]](
      Maker[String iso^]({() => recover String .> append("ran") end }))

type WrapAlias is Wrap[String iso^] val

interface val TakesAlias
  fun f[A: WrapAlias](a: A): String

class val AliasReceiver
  new val create() => None
  fun f[A: WrapAlias](a: A): String => "ran"

primitive EphemeralInAlias
  fun apply(): String =>
    let t: TakesAlias = AliasReceiver
    t.f[Wrap[String iso^]](Wrap[String iso^])

interface val TakesTag
  fun f[A: Any tag](): String

class val TagReceiver
  new val create() => None
  fun f[A: Any tag](): String => "ran"

primitive AliasedIso
  fun apply(): String => call[String iso](TagReceiver)
  fun call[A: Any iso](t: TakesTag): String => t.f[A!]()

class Holder[A]
  new create() => None

trait TakesHolder
  new create()
  fun f[B: Holder[this->String ref] ref](b: B): String

trait TakesAnyRef
  fun f[B: Any ref](b: B): String

class HolderReceiver is TakesHolder
  new create() => None
  fun f[B: Holder[this->String ref] ref](b: B): String => "HolderReceiver"

class AnyRefReceiver is TakesAnyRef
  fun f[B: Any ref](b: B): String => "AnyRefReceiver"

primitive UnionReceiver
  fun apply(): String =>
    call(HolderReceiver) + " " + call(recover val AnyRefReceiver end)

  fun call(t: (TakesHolder ref | TakesAnyRef val)): String =>
    t.f[Holder[String box] ref](Holder[String box])

  fun generic(): String =>
    call_generic[HolderReceiver ref](HolderReceiver)

  fun call_generic[Z: TakesHolder #read](z: Z): String =>
    z.f[Holder[Z->String ref] ref](Holder[Z->String ref])

interface val HasWrap
  fun wrap(): Wrap[String iso^]

class val Wrapped[X: #any*]
  new val create() => None
  fun wrap(): Wrap[X] => Wrap[X]

interface tag SendTakesWrap
  be f[A: HasWrap](a: A)

actor SendReceiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out
    _out.print("behavior: created")

  be f[A: HasWrap](a: A) =>
    _out.print("behavior: ran")

actor Main
  new create(env: Env) =>
    env.out.print("ephemeral in member: " + EphemeralInMember())
    env.out.print("ephemeral in alias: " + EphemeralInAlias())
    env.out.print("aliased iso: " + AliasedIso())
    env.out.print("union: " + UnionReceiver())
    env.out.print("generic: " + UnionReceiver.generic())

    let t: SendTakesWrap = SendReceiver(env.out)
    t.f[Wrapped[String iso^]](Wrapped[String iso^])
