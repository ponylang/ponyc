trait Describable
  fun describe(): String

interface Countable
  fun count(): USize

class Collector is Describable
  let _name: String val
  var _items: Array[String] ref

  new create(name: String val) =>
    _name = name
    _items = Array[String]

  fun ref add(item: String) =>
    _items.push(item)

  fun box size(): USize =>
    _items.size()

  fun describe(): String =>
    _name + ": " + _items.size().string() + " items"

class IsoHolder
  var _data: Array[U8] iso

  new create() =>
    _data = recover iso Array[U8] end

  fun ref set_data(data: Array[U8] iso) =>
    _data = consume data

primitive Helpers
  fun make_val_string(): String val =>
    recover val
      let s = String
      s.append("hello")
      s
    end

  fun do_recover(): String iso^ =>
    recover iso
      let x: USize = 42
      x.string().clone()
    end

actor Worker
  let _name: String val
  var _count: USize

  new create(name: String val) =>
    _name = name
    _count = 0

  be work(item: String val) =>
    _count = _count + 1

class GenericBox[A: Any val]
  let _value: A

  new create(value: A) =>
    _value = value

  fun get(): A =>
    _value

actor Main
  new create(env: Env) =>
    let collector = Collector("test")
    collector.add("one")
    let s = collector.size()
    let desc = collector.describe()

    let worker = Worker("w1")
    worker.work("task")

    let box_str = GenericBox[String]("hello")

    let helpers_result = Helpers.make_val_string()
    let iso_string = Helpers.do_recover()

class CapMethods
  var _data: USize

  new create() =>
    _data = 0

  new from_value(v: USize) =>
    _data = v

  fun box read_only(): USize =>
    _data

  fun ref mutate(v: USize) =>
    _data = v

  fun val immutable_op(): String =>
    _data.string()

  fun tag identity(): None =>
    None

  fun box partial_lookup(key: USize): USize ? =>
    if key == 0 then error end
    _data + key

  fun box with_default(a: USize, b: USize = 10): USize =>
    a + b + _data

trait Steppable
  fun step(): USize

class SteppableCollector is (Describable & Steppable)
  let _name: String val
  var _pos: USize

  new create(name: String val) =>
    _name = name
    _pos = 0

  fun describe(): String =>
    _name

  fun step(): USize =>
    _pos

trait Greetable
  fun greet(): String => "hello"
  fun farewell(): String => "goodbye"

class GreetableUser is Greetable
  new create() => None

  fun greet(): String => "hi"
  // farewell() is NOT overridden — inherited from Greetable

class _PrivateHelper
  new create() => None
  fun helper(): String => "private"

type StringOrNone is (String | None)

class DocumentedType
  """
  A type with a docstring for testing exports.
  """
  new create() => None

struct ExportStruct
  new create() => None

class ScopeFixture
  let _val_field: String val
  var _count: USize

  new create() =>
    _val_field = "field"
    _count = 0

  fun ref scope_test(): String iso^ =>
    let outer_val: String val = "hello"
    let outer_ref: String ref = "world".clone()
    recover iso
      let inner_local: USize = 42
      inner_local.string().clone()
    end

primitive UnionProducer
  fun get_value(flag: Bool): (Collector | SteppableCollector) =>
    if flag then Collector("union") else SteppableCollector("union") end

class TypeApiFixture
  fun ref use_types(env: Env) =>
    let union_val = UnionProducer.get_value(true)
    union_val.describe()
    let c: CapMethods val = CapMethods.from_value(42)
    env.out.print(c.immutable_op())
    let divergent = DivergentProducer.get(true)
    divergent.shared()
    let vp_holder = ViewpointHolder[String]("test")
    let vp_result = vp_holder.get()

class CountableItem is Countable
  var _n: USize

  new create(n: USize) =>
    _n = n

  fun count(): USize =>
    _n

class StructuralCountable
  var _n: USize

  new create(n: USize) =>
    _n = n

  fun count(): USize =>
    _n

primitive StructuralPrimitive
  fun count(): USize =>
    99

class DivergentA
  new create() => None
  fun box shared(): USize => 0
  fun box info(): String => "a"

class DivergentB
  new create() => None
  fun box shared(): USize => 0
  fun box info(): USize => 0

primitive DivergentProducer
  fun get(flag: Bool): (DivergentA | DivergentB) =>
    if flag then DivergentA else DivergentB end

class ViewpointHolder[A]
  let _data: A

  new create(data: A) =>
    _data = consume data

  fun get(): this->A =>
    _data

class ScopeInheritedHolder[S: Any val] is ScopeInherited

trait ScopeInherited
  fun pick[R: Any val](r: R): R =>
    r

trait AgentLiteralMarker
  fun mark(): String

trait AgentLiteralSource
  fun v(): (U8 | String)

  fun mk(): AgentLiteralMarker val =>
    let x = v()
    object val is AgentLiteralMarker
      fun mark(): String => x.string()
    end

class AgentLiteralHostU8 is AgentLiteralSource
  fun v(): U8 => 1

class AgentLiteralHostString is AgentLiteralSource
  fun v(): String => "s"

class ScopeLiteralCell
  var v: U32 = 1

primitive ScopeLiteralFields
  fun demo(): U32 =>
    let o = object
      let a: U32 = 10
      let cell: ScopeLiteralCell ref = ScopeLiteralCell
      let b: U32 = recover val a + 1 end
      fun get(): U32 => a + b
    end
    o.get()

class ScopeInitialiser[A: Any val]
  let first: U64 = 2
  let second: U64 = first

  new create[Bar: Any val](arg: U64, a: A) =>
    None

  new create[Bar: Any val](arg: U64, a: A) iftype A <: U8 =>
    let in_guarded = arg

  new other(arg: U64) =>
    let in_other = arg

type ScopeCellAlias is ScopeLiteralCell

type ScopeUnionAlias is (ScopeLiteralCell ref | ViewpointHolder[U8] ref)

class ScopeRecoverReasons[A: Any ref, B]
  fun demo(
    single: ScopeLiteralCell ref,
    alias: ScopeCellAlias ref,
    bare_alias: ScopeCellAlias,
    param: A,
    any_param: B,
    union: (ScopeLiteralCell ref | ViewpointHolder[U8] ref),
    union_alias: ScopeUnionAlias,
    pair: (ScopeLiteralCell ref, U8),
    view: this->ScopeLiteralCell ref)
  =>
    match union
    | let capture: ScopeLiteralCell =>
      match pair._2
      | let number: U8 =>
        recover val
          match String
          | let inner: String ref => inner.size()
          end
        end
      end
    end

class TypeApiTarget
  fun ref change() => None
  fun box look() => None

class TypeApiOther
  fun ref change() => None
  fun box look() => None
  fun box only_other() => None

actor TypeApiActor
  be behave() => None
  fun tag look() => None

class TypeApiViews[A: Any #read, B: Any #any, C: TypeApiTarget ref]
  let field: TypeApiTarget ref = TypeApiTarget
  let generic: C

  new create(generic': C) =>
    generic = generic'

  fun parameter(viewed: A->TypeApiTarget ref) =>
    viewed.look()

  fun chained(viewed: this->A->TypeApiTarget ref) =>
    viewed.look()

  fun through_tag(viewed: B->TypeApiTarget ref) =>
    viewed

  fun box in_box_method() =>
    field.look()

  fun ref in_ref_method() =>
    field.look()

  fun union(viewed: A->(TypeApiTarget ref | TypeApiOther ref)) =>
    viewed.look()

  fun union_through_tag(
    viewed: (B->TypeApiTarget ref | TypeApiOther ref))
  =>
    viewed

  fun actor_through_tag(viewed: B->TypeApiActor ref) =>
    viewed.behave()

  fun union_with_generic(viewed: (C | TypeApiOther ref)) =>
    viewed.look()

  fun box generic_field() =>
    generic.look()

  fun box inferred_local() =>
    let local = field
    local.look()

  fun narrowed(parameter': A->TypeApiTarget ref) =>
    let local: A->TypeApiTarget ref = parameter'
    iftype A <: Any ref then
      local.change()
    end
    local.look()

class ScopeNarrowing[A]
  fun recovered(parameter: A, other: A) =>
    let local: A = consume other
    recover val
      iftype A <: Any val then
        true
      else
        false
      end
    end

  fun guarded(parameter: A, other: A) iftype A <: Any val =>
    let local: A = consume other
    recover val
      true
    end

  fun captured(union: (A | None)) =>
    match consume union
    | let parameter: A =>
      let local: (A | None) = None
      iftype A <: Any val then
        recover val
          true
        end
      end
    end

  fun narrowed(parameter: A, other: A) =>
    let local: A = consume other
    iftype A <: Any val then
      recover val
        true
      end
    else
      recover val
        false
      end
    end

  fun guarded(parameter: A, other: A) => None

type InspectPair is (TypeApiTarget, U8)

class InspectAdded[A]
  let field: TypeApiTarget ref = TypeApiTarget

  fun box inferred() =>
    let local = field
    local.look()
    let flag = recover val true end
    var other = field
    other = local
    let array = [local; field]
    let flags = [recover val false end]
    take([field])

  fun take(targets: Array[TypeApiTarget box]) =>
    None

  fun as_type(union: (TypeApiTarget | InspectPair | None)) ? =>
    (union as TypeApiTarget).look()
    let target = union as TypeApiTarget
    target.look()
    (union as InspectPair)._1.look()

  fun narrowed(parameter: A, parameter': A) =>
    let local: A = consume parameter
    var other: A = consume parameter'
    iftype A <: Any val then
      other = local
      other
    end

  fun written(parameter: this->TypeApiTarget ref) =>
    None

class RecoverFields
  let iso_field: TypeApiTarget iso = recover TypeApiTarget end
  let trn_field: TypeApiTarget trn = recover TypeApiTarget end
  let ref_field: TypeApiTarget ref = TypeApiTarget
  let val_field: TypeApiTarget val = recover TypeApiTarget end
  let box_field: TypeApiTarget box = TypeApiTarget
  let tag_field: TypeApiTarget tag = TypeApiTarget
  let int_field: U8 = 0
  let alias_field: RecoverAlias = 0
  let pointer_field: Pointer[U8] tag = Pointer[U8]
  let box_int_field: U8 box = 0
  let union_field: (U8 | None) = None

  new create() =>
    let in_new = recover val U8(1) end

  new val create_val() =>
    let in_new_val = recover val U8(2) end

  fun box in_box() =>
    let in_box' = recover val U8(3) end

  fun ref in_ref() =>
    let in_ref' = recover val U8(4) end

  fun trn in_trn() =>
    let in_trn' = recover val U8(5) end

  fun val in_val() =>
    let in_val' = recover val U8(6) end
    let literal = object
      let first: TypeApiTarget box = TypeApiTarget
      let second: U8 = recover val U8(7) end
    end

  fun iso in_iso() =>
    let in_iso' = recover val U8(8) end

  fun tag in_tag() =>
    let in_tag' = recover val U8(9) end

  fun @in_bare() =>
    let in_bare' = recover val U8(10) end

  fun in_default(argument: U8 = recover val U8(11) end) =>
    None

  fun _final() =>
    let in_final = recover val U8(12) end

type RecoverAlias is U8

actor RecoverActorFields
  let ref_field: TypeApiTarget ref = TypeApiTarget
  let val_field: TypeApiTarget val = recover TypeApiTarget end

  new create() =>
    let in_new = recover val U8(13) end

  be in_behavior() =>
    let in_be = recover val U8(14) end

  fun _final() =>
    let in_final = recover val U8(15) end

class RecoverGenericField[A]
  let generic_field: A
  new create(generic_field': A) => generic_field = consume generic_field'

  fun box narrowed() =>
    iftype A <: Any val then
      let in_then = recover val U8(16) end
    else
      let in_else = recover val U8(17) end
    end

class InspectLoops
  fun loops(words: Array[String], pairs: Array[(U8, String)]) =>
    for word in words.values() do
      word.size()
    end
    for (index, other) in pairs.values() do
      other.size()
    end
    with guard = InspectGuard do
      guard.dispose()
    end
    let array = [words]
    let bytes = [as U8: 1; 2]
    for (left, right) in (words.keys(), pairs.keys()) do
      left + right
    end
    with (first, second) = (InspectGuard, InspectGuard) do
      first.dispose()
    end
    let partial = InspectGuard~dispose()

class InspectGuard
  new ref create() => None
  fun dispose() => None

type RecoveredAlias is (Recovered ref | None)
type NumberAlias is (U8 | U16)

class Recovered
  let _name: String ref = String

  fun ref no_condition(count: USize, number: NumberAlias): NumberAlias => number
  fun ref takes_ref(x: Recovered ref) => None
  fun ref takes_val(x: Recovered val) => None
  fun ref takes_tag(x: Recovered tag) => None
  fun ref takes_iso(x: Recovered iso) => None
  fun ref takes_alias(x: RecoveredAlias) => None
  fun ref takes_tuple(x: (Recovered ref, String)) => None
  fun ref returns_ref(): Recovered ref => this
  fun ref returns_box(): Recovered box => this
  fun ref returns_alias(): RecoveredAlias => None
  fun box returns_view(): this->String ref => _name
  fun box box_takes_ref(x: Recovered ref) => None
  fun tag tag_takes_ref(x: Recovered ref) => None
  fun @bare(x: U8) => None
  fun iso only_iso() => None
  fun trn only_trn() => None
  fun val only_val() => None

class RecoveredGeneric[A: Any #any, B: Any val]
  fun ref takes_a(x: A) => None
  fun ref returns_a(x: B): A ? => error
  fun ref returns_b(x: B): B => x

class OtherRecovered
  fun ref takes_ref(x: Recovered ref) => None
  fun ref takes_tag(x: Recovered val) => None
  fun ref returns_ref(): Recovered ref => Recovered
  fun box box_takes_ref(x: Recovered ref) => None
  fun tag tag_takes_ref(x: Recovered ref) => None
  fun ref only_other() => None

class NeedsRef
  fun ref different(x: U8): U8 => x

class NeedsBox
  fun box different(x: U8): U8 => x

class NeedsVal
  fun val different(x: U8): U8 => x

class RecoveredUses
  fun uses(
    an_iso: Recovered iso,
    a_trn: Recovered trn,
    a_ref: Recovered ref,
    a_generic: RecoveredGeneric[String ref, String] iso,
    with_ref: (Recovered iso | OtherRecovered ref),
    with_trn: (Recovered iso | OtherRecovered trn),
    with_box: (Recovered iso | OtherRecovered box))
  =>
    an_iso; a_trn; a_ref; a_generic; with_ref; with_trn; with_box
    make_iso()

  fun make_iso(): Recovered iso^ => recover iso Recovered end

  fun unions(
    ref_and_box: (NeedsRef iso | NeedsBox ref),
    box_is_box: (NeedsRef iso | NeedsBox box),
    ref_and_val: (NeedsRef ref | NeedsVal val))
  =>
    ref_and_box; box_is_box; ref_and_val

class CapabilitySetOnly[A: #send]
  new create() => None
