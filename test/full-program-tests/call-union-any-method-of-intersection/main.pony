// A call on a union with an intersection in it can use the method of any member
// of the intersection. In most of these calls, the first member's method
// doesn't agree with the method of the union's other member, and a later
// member's does.
use "specialized"
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @printf[I32](fmt: Pointer[U8] tag, ...)

interface Wide
  fun ref f(x: (U8 | None)): (U8 | None)
  fun ref add(x: (U8 | None)): (U8 | None)
  fun ref lam(x: ({(U8): U8} val | None)): (U8 | None)
  fun box one() => None

interface Narrow
  fun ref f(x: U8): U8
  fun ref add(x: U8): U8
  fun ref lam(x: {(U8): U8} val): U8
  fun box two() => None

interface Plain
  fun ref f(x: U8): U8
  fun ref add(x: U8): U8
  fun ref lam(x: {(U8): U8} val): U8
  fun box three() => None

type Both is (Wide & Narrow)
type Written is ((Wide & Narrow) | Plain)
type Reversed is (Plain | (Wide & Narrow))
type Aliased is (Both | Plain)

class C
  new create() => None
  fun ref f(x: (U8 | None)): U8 => try (x as U8) + 1 else 0 end
  fun ref add(x: (U8 | None)): U8 => try (x as U8) + 2 else 0 end
  fun ref lam(x: ({(U8): U8} val | None)): U8 =>
    try (x as {(U8): U8} val)(3) else 0 end
  fun box one() => None
  fun box two() => None

class D
  new create() => None
  fun ref f(x: U8): U8 => x + 10
  fun ref add(x: U8): U8 => x + 20
  fun ref lam(x: {(U8): U8} val): U8 => x(30)
  fun box three() => None

primitive Calls
  fun written(x: Written): U8 => x.f(1)
  fun reversed(x: Reversed): U8 => x.f(1)
  fun aliased(x: Aliased): U8 => x.f(1)
  fun named(x: Written): U8 => x.f(where x = 1)
  fun infix(x: Written): U8 => x + 1
  fun lambda(x: Written): U8 => x.lam({(y) => y + 1 })
  fun chain(x: Written): U8 => x.>f(1).f(2)

  fun partial_application(x: Written): U8 =>
    let g = x~f()
    g(1)

  // This only has to compile. The format doesn't print the address.
  fun address(x: Written): Bool => @printf("".cstring(), addressof x.f) == 0

primitive InGeneric
  fun f[X: Written](x: X): U8 => x.f(where x = 1)
  fun chain[X: Written](x: X): X => x.>f(1)

class Holder
  let _x: Written
  new create(x: Written) => _x = x
  fun ref apply(): U8 => _x.f(1)

interface WideBox
  fun box f(x: (U8 | None)): (U8 | None)
  fun box one() => None

interface NarrowBox
  fun box f(x: U8): U8
  fun box two() => None

interface PlainBox
  fun box f(x: U8): U8
  fun box three() => None

class BoxHolder
  // The type of the field in this method is a view through `this`.
  let _x: ((WideBox & NarrowBox) | PlainBox)
  new create(x: ((WideBox & NarrowBox) | PlainBox)) => _x = x
  fun box apply(): U8 => _x.f(1)

class BoxC
  new create() => None
  fun box f(x: (U8 | None)): U8 => 3
  fun box one() => None
  fun box two() => None

class BoxD
  new create() => None
  fun box f(x: U8): U8 => x + 12
  fun box three() => None

interface WideAdd
  fun box add(x: (U8 | None)): (U8 | None)
  fun box one() => None

interface NarrowAdd
  fun box add(x: U8): U8
  fun box two() => None

interface PlainAdd
  fun box add(x: U8): U8
  fun box three() => None

class AddC
  new trn create() => None
  fun box add(x: (U8 | None)): U8 => 4
  fun box one() => None
  fun box two() => None

class AddD
  new trn create() => None
  fun box add(x: U8): U8 => x + 13
  fun box three() => None

class InfixOnAlias
  // The operator uses an alias of this field, and that isn't a trn.
  let _x: ((WideAdd trn & NarrowAdd trn) | PlainAdd trn)
  new create(x: ((WideAdd trn & NarrowAdd trn) | PlainAdd trn)) =>
    _x = consume x
  fun ref apply(): U8 => _x + 1

interface WidePartial
  fun ref f(x: (U8 | None)): (U8 | None) ?
  fun box one() => None

primitive Partial
  // Only the method that the call doesn't use can raise an error.
  fun apply(x: ((WidePartial & NarrowOnly) | PlainOnly)): U8 => x.f(1)

interface NarrowOnly
  fun ref f(x: U8): U8
  fun box two() => None

interface PlainOnly
  fun ref f(x: U8): U8
  fun box three() => None

interface val Make
  new val create()

interface NeedsMade
  fun ref g[A: Make val](): U8
  fun box one() => None

interface TakesAny
  fun ref g[A: Any val](): (U8 | None)
  fun box two() => None

interface TakesMake
  fun ref g[A: Any val](): (U8 | None | String)
  fun box three() => None

class G1
  new create() => None
  fun ref g[A: Any val](): U8 => 1
  fun box one() => None
  fun box two() => None

class G2
  new create() => None
  fun ref g[A: Any val](): String => "G2"
  fun box three() => None

interface WideGeneric
  fun ref g[A: Any val](): (U8 | None)
  fun box one() => None

interface NarrowGeneric
  fun ref g[A: Any val](): (U8 | String)
  fun box two() => None

interface PlainGeneric
  fun ref g[A: Any val](): String
  fun box three() => None

primitive Generic
  fun apply(x: ((NeedsMade & TakesAny) | TakesMake)): (U8 | None | String) =>
    x.g[Make val]()

  fun narrow(x: ((WideGeneric & NarrowGeneric) | PlainGeneric)): (U8 | String)
  =>
    x.g[Make val]()

interface OneOfThree[B: Any val]
  fun ref g[A: B](): (U8 | None | String)
  fun box two() => None

primitive Unchanged
  // The object can be of either member of the union, so the result has the
  // types of both. NeedsMade's method can't take the type argument.
  fun apply(x: ((NeedsMade & OneOfThree[Make val]) | TakesOne[Make val]))
    : (U8 | None | String)
  =>
    x.g[Make val]()

interface NeedsMadeNumber
  fun ref h[A: Make val](): U8
  fun box one() => None

class val Made is Make
  new val create() => None

interface NeedsMadeClass
  fun ref h[A: Made](): U8
  fun box four() => None

interface TakesAnyNumber[B: Any val]
  fun ref h[A: B](): (U8 | None)
  fun box two() => None

interface TakesOneNumber[B: Any val]
  fun ref h[A: B](): U8
  fun box three() => None

type Nested is (NeedsMadeClass & TakesAnyNumber[Make val])

class NumberC
  new create() => None
  fun ref h[A: Any val](): U8 => 8
  fun box one() => None
  fun box two() => None
  fun box four() => None

class NumberD
  new create() => None
  fun ref h[A: Any val](): U8 => 18
  fun box three() => None

primitive ConcreteTypeArgument
  // NeedsMadeNumber's method can't take the type argument, so its result
  // doesn't make the call's result narrower. The object's own method can.
  fun apply(x: (TakesOneNumber[Make val] |
    (NeedsMadeNumber & TakesAnyNumber[Make val]))): (U8 | None)
  =>
    x.h[Make val]()

  fun swapped(x: (TakesOneNumber[Make val] |
    (TakesAnyNumber[Make val] & NeedsMadeNumber))): (U8 | None)
  =>
    x.h[Make val]()

  fun last(x: ((NeedsMadeNumber & TakesAnyNumber[Make val]) |
    TakesOneNumber[Make val])): (U8 | None)
  =>
    x.h[Make val]()

  fun swapped_last(x: ((TakesAnyNumber[Make val] & NeedsMadeNumber) |
    TakesOneNumber[Make val])): (U8 | None)
  =>
    x.h[Make val]()

  fun nested(x: (TakesOneNumber[Make val] | (Nested & NeedsMadeNumber)))
    : (U8 | None)
  =>
    x.h[Make val]()

interface ViewNarrow
  new create()
  fun box f(): (U8 | None)
  fun box one() => None

interface ViewWide
  fun box f(): (this->String ref | U8)
  fun box two() => None

interface ViewOther[X: ViewNarrow #read]
  fun box f(): X->String ref
  fun box three() => None

class ViewC
  new create() => None
  fun box f(): U8 => 1
  fun box one() => None
  fun box two() => None

class ViewD
  new create() => None
  fun box f(): String ref => String.>append("ViewD")
  fun box three() => None

primitive ViewOfTypeParameter
  // `this` in the method of X's constraint stands for X. With a `box` member,
  // it would be `box`.
  fun apply[X: (ViewNarrow #read & ViewWide #read)](x: (X | ViewOther[X] ref))
    : (X->String ref | U8)
  =>
    x.f()

  fun swapped[X: (ViewWide #read & ViewNarrow #read)](
    x: (X | ViewOther[X] ref))
    : (X->String ref | U8)
  =>
    x.f()

interface EqWide
  fun box eq(o: (U8 | None)): (Bool | None)
  fun box one() => None

interface EqNarrow
  fun box eq(o: U8): Bool
  fun box two() => None

interface EqOther
  fun box eq(o: U8): Bool
  fun box three() => None

class EqC
  new create() => None
  fun box eq(o: (U8 | None)): Bool =>
    match o
    | let n: U8 => n == 1
    else
      false
    end
  fun box one() => None
  fun box two() => None

class EqD
  new create() => None
  fun box eq(o: U8): Bool => o == 2
  fun box three() => None

primitive ValuePattern
  // A value pattern calls its eq.
  fun apply(x: U8, y: ((EqWide & EqNarrow) | EqOther)): U8 =>
    match x
    | y => 1
    else
      0
    end

interface FirstName
  fun ref g[A: Any val](x: U8): (U8 | None)
  fun box one() => None

interface OtherName
  fun ref g[A: Make val](y: U8): (U8 | String)
  fun box two() => None

interface ThirdName
  fun ref g[A: Any val](x: U8): (U8 | String)
  fun box four() => None

interface UnionName
  fun ref g[A: Any val](x: U8): String
  fun box three() => None

class NameC
  new create() => None
  fun ref g[A: Any val](x: U8): U8 => x
  fun box one() => None
  fun box two() => None
  fun box four() => None

class NameD
  new create() => None
  fun ref g[A: Any val](x: U8): String => "NameD"
  fun box three() => None

primitive NamedArgument
  // OtherName's method can't take the type argument, so its parameter name
  // doesn't count.
  fun apply(x: ((FirstName & OtherName & ThirdName) | UnionName))
    : (U8 | String)
  =>
    x.g[Make val](where x = 3)

interface NeedsFirstMade
  fun ref k[A: Make val, B: Any val](): (U8 | String)
  fun box one() => None

interface DefaultMake
  fun ref k[A: Any val, B: Any val = Made](): (U8 | None)
  fun box two() => None

interface DefaultMade
  fun ref k[A: Any val, B: Make val = Made](): (U8 | None)
  fun box three() => None

class DefaultTypeC
  new create() => None
  fun ref k[A: Any val, B: Any val](): U8 =>
    iftype B <: Made then 1 else 2 end
  fun box one() => None
  fun box two() => None

class DefaultTypeD
  new create() => None
  fun ref k[A: Any val, B: Any val](): U8 =>
    iftype B <: Made then 11 else 12 end
  fun box three() => None

primitive DefaultTypeArgument
  // NeedsFirstMade's method has no default type argument, so it doesn't count.
  // The defaults of the other two are the same type.
  fun apply(x: ((NeedsFirstMade & DefaultMake) | DefaultMade))
    : (U8 | None)
  =>
    x.k[Make val]()

interface TakesOne[B: Any val]
  fun ref g[A: B](): (U8 | None)
  fun box three() => None

interface WideApply
  fun ref apply(x: ({(U8): U8} val | None)): (U8 | None)
  fun box one() => None

interface NarrowApply
  fun ref apply(x: {(U8): U8} val): U8
  fun box two() => None

interface PlainApply
  fun ref apply(x: {(U8): U8} val): U8
  fun box three() => None

class ApplyC
  new create() => None
  fun ref apply(x: ({(U8): U8} val | None)): U8 =>
    try (x as {(U8): U8} val)(40) else 0 end
  fun box one() => None
  fun box two() => None

class ApplyD
  new create() => None
  fun ref apply(x: {(U8): U8} val): U8 => x(50)
  fun box three() => None

primitive ApplyLambda
  fun apply(x: ((WideApply & NarrowApply) | PlainApply)): U8 =>
    x({(y) => y + 1 })

interface RefWide
  fun ref f(): (U8 | None)
  fun box one() => None

interface RefText
  fun ref f(): (U8 | String)
  fun box two() => None

interface BoxText
  fun box f(): (U8 | None | String)
  fun box three() => None

interface PlainText
  fun box f(): (U8 | String)
  fun box four() => None

class TextC
  new create() => None
  fun box f(): U8 => 6
  fun box one() => None
  fun box two() => None
  fun box three() => None

class TextD
  new create() => None
  fun box f(): String => "TextD"
  fun box four() => None

primitive Capability
  // A PlainText box receiver can't call the ref methods.
  fun apply(x: ((RefWide ref & RefText ref & BoxText ref) | PlainText box))
    : (U8 | None | String)
  =>
    x.f()

interface FirstRef
  fun ref f(): U8
  fun box one() => None

interface SecondBox
  fun box f(): (U8 | None)
  fun box two() => None

interface OtherBox
  fun box f(): U8
  fun box three() => None

class BoxOnlyC
  new create() => None
  fun box f(): U8 => 5
  fun box one() => None
  fun box two() => None

class BoxOnlyD
  new create() => None
  fun box f(): U8 => 15
  fun box three() => None

primitive CapabilityInConstraint
  // The first member's method agrees with OtherBox's, but the receiver can't
  // call it.
  fun apply[X: ((FirstRef box & SecondBox box) | OtherBox box)](x: X)
    : (U8 | None)
  =>
    x.f()

interface Special[X: Any val]
  fun box f(): U8 iftype X <: U8
  fun box f(): (U8 | None | String)
  fun box one() => None

interface NotSpecial
  fun box f(): U8
  fun box two() => None

interface PlainSpecial
  fun box f(): (None | String)
  fun box three() => None

class SpecialC
  new create() => None
  fun box f(): U8 => 7
  fun box one() => None
  fun box two() => None

class SpecialD
  new create() => None
  fun box f(): None => None
  fun box three() => None

primitive Specialized
  // Only the result of the method without a guard includes that of the union's
  // other member.
  fun apply(x: ((NotSpecial & Special[U8]) | PlainSpecial))
    : (U8 | None | String)
  =>
    x.f()

interface NeedsMadeSpecialized
  fun box f[A: Make val](x: (U8 | None) = 1): (U8 | None)
  fun box one() => None

interface TakesAnySpecialized
  fun box f[A: Any val](x: (U8 | None) = 1): U8
  fun box three() => None

class DefaultC
  new create() => None
  fun box f[A: Any val](x: (U8 | None) = 1): U8 => try x as U8 else 0 end
  fun box one() => None
  fun box two() => None

class DefaultD
  new create() => None
  fun box f[A: Any val](x: (U8 | None) = 1): U8 =>
    try (x as U8) + 1 else 0 end
  fun box three() => None

primitive DefaultArgument
  // The call can omit the argument because each method that it can run has a
  // default argument. The one of the interface in the other package uses a
  // private type there. The object's own default argument runs.
  fun apply(x: ((NeedsMadeSpecialized & Specialization[U8]) |
    TakesAnySpecialized)): (U8 | None)
  =>
    x.f[Make val]()

// The results of get are equivalent tuples that can't be joined, because no
// union can have their structs. Those of pair can be joined.
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

primitive Area is (WidthFirst & HeightFirst)
  fun area(x: U32, y: U32): U32 => (x * 10) + y

struct AreaStruct[X: Any val]
  var text: String
  new create(text': String) => text = text'

type AreaTuples is
  ((U8, AreaStruct[WidthFirst]) | (U8, AreaStruct[HeightFirst]))

type AreaPair is ((WidthFirst, U32) | (HeightFirst, U32))

type WidthPair is (WidthFirst, U32)

type HeightPair is (HeightFirst, U32)

interface GivesWidthFirst
  fun get(): (U8, AreaStruct[WidthFirst])
  fun pair(): (WidthFirst, U32)

interface GivesHeightFirst
  fun get(): (U8, AreaStruct[HeightFirst])
  fun pair(): (HeightFirst, U32)
  fun second() => None

class FirstGiver is GivesWidthFirst
  fun get(): (U8, AreaStruct[WidthFirst]) =>
    (1, AreaStruct[WidthFirst]("first".clone()))
  fun pair(): (WidthFirst, U32) => (Area, 1)

class SecondGiver is GivesHeightFirst
  fun get(): (U8, AreaStruct[HeightFirst]) =>
    (2, AreaStruct[HeightFirst]("second".clone()))
  fun pair(): (HeightFirst, U32) => (Area, 2)

actor TupleHolder
  let _env: Env
  var _one: AreaTuples
  let _many: Array[AreaTuples] = []

  new create(env: Env) =>
    _env = env
    _one = _get(FirstGiver)

    for n in [as U8: 0; 1; 2; 3].values() do
      _many.push(_get(if (n % 2) == 0 then FirstGiver else SecondGiver end))
    end

    @pony_triggergc(@pony_ctx())
    show()

  fun tag _get(x: (GivesWidthFirst | GivesHeightFirst)): AreaTuples => x.get()

  be show() =>
    _env.out.print(_text(_one))

    for t in _many.values() do
      _env.out.print(_text(t))
    end

    let x: (GivesWidthFirst | GivesHeightFirst) = SecondGiver
    let p = x.pair()
    _env.out.print(p._1.area(2, 3).string() + " " + p._2.string())
    let w: ((WidthFirst, U32) | (HeightFirst, U32)) = (Area, 7)
    _env.out.print(w._1.area(4, 5).string() + " " + w._2.string())

    let pairs: Array[AreaPair] = [(Area, 8)]
    try _env.out.print(pairs(0)?._1.area(6, 7).string()) end

    let named: Array[(WidthPair | HeightPair)] = [(Area, 9)]
    let joined: Array[((WidthFirst | HeightFirst), U32)] = named
    try _env.out.print(joined(0)?._1.area(8, 9).string()) end
    try _env.out.print(named(0)?._2.string()) end

    let mixed: Array[AreaTuples] = [_get(SecondGiver)]
    let same: Array[(U8, AreaStruct[WidthFirst])] = mixed
    try _env.out.print(same(0)?._2.text) end

  fun _text(t: this->AreaTuples): String =>
    match t
    | (let n: U8, let s: this->AreaStruct[WidthFirst]) =>
      n.string() + " " + s.text
    end

actor Main
  new create(env: Env) =>
    _print(env, "written", Calls.written(C), Calls.written(D))
    _print(env, "reversed", Calls.reversed(C), Calls.reversed(D))
    _print(env, "aliased", Calls.aliased(C), Calls.aliased(D))
    _print(env, "named", Calls.named(C), Calls.named(D))
    _print(env, "infix", Calls.infix(C), Calls.infix(D))
    _print(env, "lambda", Calls.lambda(C), Calls.lambda(D))
    _print(env, "chain", Calls.chain(C), Calls.chain(D))
    _print(env, "partial application", Calls.partial_application(C),
      Calls.partial_application(D))
    _print(env, "address", Calls.address(C), Calls.address(D))
    _print(env, "generic", InGeneric.f[C](C), InGeneric.f[D](D))
    _print(env, "generic with the union", InGeneric.f[Written](C),
      InGeneric.f[Written](D))
    _print(env, "generic chain", InGeneric.chain[C](C).f(4),
      InGeneric.chain[D](D).f(4))
    _print(env, "field", Holder(C)(), Holder(D)())
    _print(env, "box field", BoxHolder(BoxC)(), BoxHolder(BoxD)())
    _print(env, "infix on alias", InfixOnAlias(AddC)(), InfixOnAlias(AddD)())
    _print(env, "partial", Partial(C), Partial(D))
    _print(env, "type argument", Generic(G1), Generic(G2))
    _print(env, "narrow type argument", Generic.narrow(G1), Generic.narrow(G2))
    _print(env, "apply", ApplyLambda(ApplyC), ApplyLambda(ApplyD))
    _print(env, "capability", Capability(TextC), Capability(TextD))
    _print(env, "capability in constraint",
      CapabilityInConstraint[BoxOnlyC box](BoxOnlyC),
      CapabilityInConstraint[BoxOnlyD box](BoxOnlyD))
    _print(env, "specialized", Specialized(SpecialC), Specialized(SpecialD))
    _print(env, "default argument", DefaultArgument(DefaultC),
      DefaultArgument(DefaultD))
    _print(env, "concrete type argument", ConcreteTypeArgument(NumberC),
      ConcreteTypeArgument(NumberD))
    _print(env, "concrete type argument, swapped",
      ConcreteTypeArgument.swapped(NumberC),
      ConcreteTypeArgument.swapped(NumberD))
    _print(env, "concrete type argument, last",
      ConcreteTypeArgument.last(NumberC), ConcreteTypeArgument.last(NumberD))
    _print(env, "concrete type argument, swapped, last",
      ConcreteTypeArgument.swapped_last(NumberC),
      ConcreteTypeArgument.swapped_last(NumberD))
    _print(env, "nested concrete type argument",
      ConcreteTypeArgument.nested(NumberC),
      ConcreteTypeArgument.nested(NumberD))
    _print(env, "view of type parameter",
      _view(ViewOfTypeParameter[ViewC ref](ViewC)),
      _view(ViewOfTypeParameter[ViewC ref](ViewD)))
    _print(env, "view of type parameter, swapped",
      _view(ViewOfTypeParameter.swapped[ViewC ref](ViewC)),
      _view(ViewOfTypeParameter.swapped[ViewC ref](ViewD)))
    _print(env, "value pattern", ValuePattern(1, EqC), ValuePattern(1, EqD))
    _print(env, "value pattern, other value", ValuePattern(2, EqC),
      ValuePattern(2, EqD))
    _print(env, "named argument", NamedArgument(NameC), NamedArgument(NameD))
    _print(env, "default type argument", DefaultTypeArgument(DefaultTypeC),
      DefaultTypeArgument(DefaultTypeD))
    env.out.print("unchanged: " + Unchanged(G1).string())
    TupleHolder(env)

  fun _view(x: (String box | U8)): String => x.string()

  fun _print(env: Env, name: String, c: Stringable, d: Stringable) =>
    env.out.print(name + ": " + c.string() + " " + d.string())
