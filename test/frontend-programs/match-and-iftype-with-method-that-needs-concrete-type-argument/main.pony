// NeedsConcrete's f needs a concrete type argument, and Takes[Make val]'s f
// doesn't, so NeedsConcrete isn't a Takes[Make val]. A match and an iftype must
// not take the branch for it. AnyArgument's f takes any type argument, so the
// same branches run for it. Expects "other", "other", "takes" and "takes".
//
// The constraint of Both's f only allows a val or a tag. Shares's f and Sends's
// f take those, and OnlyVal's f doesn't take a tag. So a match, an `as` and an
// iftype take the branch for Both only for the first two, and a call selects
// the specialization for Both. The first case of a match is chosen, also if a
// later one names the class. Expects "share share both both both", "send send
// both both both", "other other other other other" and "both shares".
//
// Both and BothShare accept the same type arguments for f, so Box1[Both] and
// Box1[BothShare] are the same type. Expects "box box other".
//
// Each KeepsVal[C] is a TakesVal[C]. For a C that is a Named ref, no type
// argument fits the constraint of f, but other methods can still be called
// through the interface. The same goes for KeepsAny, where the types or the
// capabilities rule out each choice from the unions. In KeepsOnlyVal, C is a
// tuple, and that only fits if each element does. In KeepsBoth, an earlier
// check of f needs the answer for only a part of a union. In KeepsAlias, the
// constraints of f and g are only related if X and Y are the same type. In
// KeepsLimited, C limits what B can be, also if C is a tuple. Expects "named 1
// 2 3 3 4 5 6 7 8 9 10 11 12".
//
// For a value of the type parameter A, a part of the constraint that no value
// can have doesn't count, and neither does a tuple with such an element.
// Nothing can call put of TakesUncallable. Expects "keeps also", "keeps also"
// and "keeps also".
interface val Make
  new val create()

interface val Takes[X: Any val]
  fun f[A: X](): String

class val NeedsConcrete
  new val create() => None
  fun f[A: Make val](): String =>
    A.create()
    "needs concrete"

class val AnyArgument
  new val create() => None
  fun f[A: Any val](): String => "any argument"

primitive Check
  fun by_match(a: Any val): String =>
    match a
    | let t: Takes[Make val] => "takes"
    else
      "other"
    end

  fun by_iftype[A: Any val](): String =>
    iftype A <: Takes[Make val] then "takes" else "other" end

trait Named
  fun tag name(): String => "named"

class val Someone is Named
  new val create() => None

interface val Both
  fun f[A: (Named #any & Any #share)](a: A): String

class val Shares
  new val create() => None
  fun f[A: Named #share](a: A): String => "share"

class val Sends
  new val create() => None
  fun f[A: Named #send](a: A): String => "send"

class val OnlyVal
  new val create() => None
  fun f[A: Named val](a: A): String => "val"

interface val BothShare
  fun f[A: Named #share](a: A): String

interface val BothVal
  fun f[A: Named val](a: A): String

class val Box1[X]
  new val create() => None

primitive CheckBox
  fun apply(x: Any val): String =>
    match x
    | let b: Box1[BothShare] => "box"
    else
      "other"
    end

  fun same(x: Box1[Both]): Box1[BothShare] => x

interface TakesVal[C: Named #any]
  fun f[A: (C & Any val)](): U8
  fun number(): U8

class KeepsVal[C: Named #any]
  let _number: U8
  new create(number': U8) => _number = number'
  fun f[A: Named val](): U8 => 0
  fun number(): U8 => _number

class Other

interface TakesChoice[C: Named #read]
  fun f[A: ((C | Someone tag) & (Named box | Other tag))](): U8
  fun number(): U8

class KeepsAny[C: Named #read]
  fun f[A: Named #read](): U8 => 0
  fun number(): U8 => 3

interface TakesOnlyVal[C: Any #any]
  fun f[A: (C & Any val)](): U8
  fun g[A: (C & Any tag)](): U8
  fun number(): U8

class KeepsOnlyVal[C: Any #any]
  let _number: U8
  new create(number': U8) => _number = number'
  fun f[A: C val](): U8 => 0
  fun g[A: (Named #any | C tag)](): U8 => 0
  fun number(): U8 => _number

class AlsoOnlyVal[C: Any #any]
  let _name: String = "also"
  new create() => None
  fun f[A: (C & Any val)](): U8 => 0
  fun g[A: (C & Any tag)](): U8 => 0
  fun number(): U8 => _name.size().u8() - 1

interface HasI
  fun tag i(x: HasNoI tag): U8

interface HasNoI
  fun tag no_i(): U8

class Unfit is Named
  new create() => None
  fun tag i(x: String): U8 => 1

interface TakesBoth[C: Named ref]
  fun f[A: (C & Other)](): U8
  fun g[A: (C & Other)](): U8
  fun number(): U8

class KeepsBoth[C: Named ref]
  fun f[A: (HasI | HasNoI)](): U8 => 0
  fun g[A: HasI](): U8 => 0
  fun number(): U8 => 7

class KeepsBothSwapped[C: Named ref]
  fun f[A: HasI](): U8 => 0
  fun g[A: (HasI | HasNoI)](): U8 => 0
  fun number(): U8 => 8

class val Wrapped[X: Any val] is (Named & Making)
  new val create() => None

trait Making

class Another

type OrWrapped[X: Any val] is ((Another val & Other val) | Wrapped[X] val)

interface TakesAlias[X: Any val, Y: Any val]
  fun f[A: (OrWrapped[X] & Making val)](): U8
  fun g[A: OrWrapped[Y]](): U8

class KeepsAlias[X: Any val, Y: Any val]
  fun f[A: Named val](): U8 => 0
  fun g[A: Named val](): U8 => 9

class AlsoKeepsAlias[X: Any val, Y: Any val]
  fun f[A: Named val](): U8 => 0
  fun g[A: Named val](): U8 => 10

interface TakesLimited[C: Any val]
  fun f[B: Any #any, A: (C & B)](): U8
  fun number(): U8

class KeepsLimited[C: Any val]
  let _number: U8
  new create(number': U8) => _number = number'
  fun f[B: Any #any, A: B val](): U8 => 0
  fun number(): U8 => _number

class AlsoKeepsLimited[C: Any val]
  let _name: String = "also limited"
  new create() => None
  fun f[B: Any #any, A: B val](): U8 => 0
  fun number(): U8 => _name.size().u8()

primitive CheckInstances
  fun limited[C: Any val](x: TakesLimited[C]): U8 => x.number()
  fun as_limited[C: Any val](x: KeepsLimited[C]): U8 => limited[C](x)
  fun also_limited[C: Any val](x: AlsoKeepsLimited[C]): U8 => limited[C](x)

  fun as_alias[X: Any val, Y: Any val](first: Bool): U8 =>
    let x: TakesAlias[X, Y] =
      if first then KeepsAlias[X, Y] else AlsoKeepsAlias[X, Y] end
    x.g[Wrapped[Y] val]()

  fun as_only_val[C: Any #any](x: KeepsOnlyVal[C]): TakesOnlyVal[C] => x
  fun only_val_number[C: Any #any](x: TakesOnlyVal[C]): U8 => x.number()
  fun as_both[C: Named ref](x: KeepsBoth[C]): TakesBoth[C] => x
  fun as_swapped[C: Named ref](x: KeepsBothSwapped[C]): TakesBoth[C] => x

  fun as_val[C: Named #any](x: KeepsVal[C]): TakesVal[C] => x
  fun as_choice[C: Named #read](x: KeepsAny[C]): TakesChoice[C] => x

  fun apply(): String =>
    " ".join(
      [ "named"
        as_val[Named val](KeepsVal[Named val](1)).number().string()
        as_val[Named ref](KeepsVal[Named ref](2)).number().string()
        as_choice[Named ref](KeepsAny[Named ref]).number().string()
        only_val_number[(Named ref, U8)](AlsoOnlyVal[(Named ref, U8)]).string()
        as_only_val[(Named ref, U8)](
          KeepsOnlyVal[(Named ref, U8)](4)).number().string()
        as_only_val[(Named val, U8)](
          KeepsOnlyVal[(Named val, U8)](5)).number().string()
        as_only_val[((Named ref, U8) | None)](
          KeepsOnlyVal[((Named ref, U8) | None)](6)).number().string()
        as_both[Unfit](KeepsBoth[Unfit]).number().string()
        as_swapped[Unfit](KeepsBothSwapped[Unfit]).number().string()
        as_alias[U8, U8](true).string()
        as_alias[U8, U8](false).string()
        as_limited[(U8, U8)](KeepsLimited[(U8, U8)](11)).string()
        also_limited[(U8, U8)](AlsoKeepsLimited[(U8, U8)]).string()
      ].values())

primitive CheckBoth
  fun apply[B: Any val](b: B): String =>
    " ".join(
      [ by_match(b)
        by_as(b)
        by_iftype[B]()
        by_second_iftype[B]()
        by_specialization[B]() ].values())

  fun by_specialization[B: Any val](): String => "other"
  fun by_specialization[B: Any val](): String iftype B <: Both => "both"

  fun both_first(b: Any val): String =>
    match b
    | let x: Both => "both"
    | let x: Shares => "shares"
    else
      "other"
    end

  fun shares_first(b: Any val): String =>
    match b
    | let x: Shares => "shares"
    | let x: Both => "both"
    else
      "other"
    end

  fun by_match(b: Any val): String =>
    let someone: Someone tag = Someone
    match b
    | let x: Both => x.f[Someone tag](someone)
    else
      "other"
    end

  fun by_as(b: Any val): String =>
    try (b as Both).f[Someone val](Someone) else "other" end

  fun by_iftype[B: Any val](): String =>
    iftype B <: Both then "both" else "other" end

  fun by_second_iftype[B: Any val](): String =>
    iftype B <: Stringable val then
      "string"
    elseif B <: Both then
      "both"
    else
      "other"
    end

class val Lone
  new val create() => None

interface TakesPart[C: Any #any]
  fun put[A: ((C iso & Named val) | C)](x: A): String

class KeepsPart[C: Any #any]
  new create() => None
  fun put[A: C](x: C): String => "keeps"

class AlsoPart[C: Any #any]
  new create() => None
  fun put[A: ((C iso & Named val) | C)](x: A): String => "also"

interface TakesNoTuple[C: Any #any]
  fun put[A: (Any val & (Named #any | C ref))](x: A): String

class KeepsNoTuple[C: Any #any]
  new create() => None
  fun put[A: Named val](x: Named val): String => "keeps"

class AlsoNoTuple[C: Any #any]
  new create() => None
  fun put[A: (Any val & (Named #any | C ref))](x: A): String => "also"

interface TakesUncallable[C: Any #any]
  fun put[A: (C & Any #share)](x: A): String
  fun name(): String

class KeepsUncallable[C: Any #any]
  new create() => None
  fun put[A: (C & Any #share)](x: Any tag): String => "put"
  fun name(): String => "keeps"

class AlsoUncallable[C: Any #any]
  new create() => None
  fun put[A: (C & Any #share)](x: A): String => "put"
  fun name(): String => "also"

primitive CheckValues
  fun part[C: Any #any](x: KeepsPart[C]): TakesPart[C] => x
  fun no_tuple[C: Any #any](x: KeepsNoTuple[C]): TakesNoTuple[C] => x
  fun uncallable[C: Any #any](x: KeepsUncallable[C]): TakesUncallable[C] => x

  fun parts(): String =>
    let also: TakesPart[Lone val] = AlsoPart[Lone val]
    part[Lone val](KeepsPart[Lone val]).put[Lone val](Lone) + " " +
      also.put[Lone val](Lone)

  fun tuples(): String =>
    let also: TakesNoTuple[(U8, U8)] = AlsoNoTuple[(U8, U8)]
    no_tuple[(U8, U8)](KeepsNoTuple[(U8, U8)]).put[Someone val](Someone) +
      " " + also.put[Someone val](Someone)

  fun names(): String =>
    let also: TakesUncallable[Named ref] = AlsoUncallable[Named ref]
    uncallable[Named ref](KeepsUncallable[Named ref]).name() + " " +
      also.name()

actor Main
  new create(env: Env) =>
    env.out.print(Check.by_match(NeedsConcrete))
    env.out.print(Check.by_iftype[NeedsConcrete]())
    env.out.print(Check.by_match(AnyArgument))
    env.out.print(Check.by_iftype[AnyArgument]())
    env.out.print(CheckBoth[Shares](Shares))
    env.out.print(CheckBoth[Sends](Sends))
    env.out.print(CheckBoth[OnlyVal](OnlyVal))
    env.out.print(
      CheckBoth.both_first(Shares) + " " + CheckBoth.shares_first(Shares))
    env.out.print(
      " ".join(
        [ CheckBox(Box1[Both])
          CheckBox(CheckBox.same(Box1[Both]))
          CheckBox(Box1[BothVal]) ].values()))
    env.out.print(CheckInstances())
    env.out.print(CheckValues.parts())
    env.out.print(CheckValues.tuples())
    env.out.print(CheckValues.names())
