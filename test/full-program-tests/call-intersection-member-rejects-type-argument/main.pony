// In a generic call on an intersection, only one member's method has to accept
// the type arguments. In these calls, another member's method doesn't. The body
// of that method, or of the method of a class that implements only that member,
// isn't valid for the type arguments, and no call runs it with them.
interface val Make
  new val create()

interface val Named
  fun name(): String

trait val NeedsMake
  fun f[A: Make val](): String

trait val TakesAny
  fun f[A: Any val](): String

class val OnlyNeedsMake is NeedsMake
  new val create() => None
  fun f[A: Make val](): String => A.create(); "OnlyNeedsMake"

class val Both is (NeedsMake & TakesAny)
  new val create() => None
  fun f[A: Any val](): String => "Both"

primitive Constructor
  fun apply(out: OutStream) =>
    let only: NeedsMake = OnlyNeedsMake
    let a: (NeedsMake & TakesAny) = Both
    let b: (TakesAny & NeedsMake) = Both
    out.print("constructor: " + a.f[U8]() + " " + b.f[U8]() + " " +
      only.f[Both]())

  fun partial_application(out: OutStream) =>
    let only: NeedsMake = OnlyNeedsMake
    let a: (NeedsMake & TakesAny) = Both
    let g = a~f[U16]()
    out.print("partial application: " + g())

trait val DefaultBody
  fun f[A: Named val](a: A): String => a.name()

trait val DefaultTakesAny
  fun f[A: Any val](a: A): String

class val DefaultBoth is (DefaultBody & DefaultTakesAny)
  fun f[A: Any val](a: A): String => "DefaultBoth"

primitive Default
  fun apply(out: OutStream) =>
    let a: (DefaultBody & DefaultTakesAny) = DefaultBoth
    out.print("default body: " + a.f[U8](1))

trait val AliasA
  fun f[A: Named val](a: A): String

trait val AliasB
  fun f[A: Named val](a: A): String
  fun b(): U8

trait val AliasC
  fun f[A: Any val](a: A): String

type AliasAB is (AliasA & AliasB)

class val OnlyAliasAB is AliasAB
  fun f[A: Named val](a: A): String => a.name()
  fun b(): U8 => 1

class val AliasAll is (AliasA & AliasB & AliasC)
  fun f[A: Any val](a: A): String => "AliasAll"
  fun b(): U8 => 2

primitive Alias
  fun apply(out: OutStream) =>
    let only: AliasAB = OnlyAliasAB
    let a: (AliasAB & AliasC) = AliasAll
    out.print("alias: " + a.f[U8](1))

trait val BareNeedsMake
  fun @f[A: Make val](): U32

trait val BareTakesAny
  fun @f[A: Any val](): U32

class val OnlyBareNeedsMake is BareNeedsMake
  fun @f[A: Make val](): U32 => A.create(); 1

class val BareBoth is (BareNeedsMake & BareTakesAny)
  fun @f[A: Any val](): U32 => 2

primitive Bare
  fun apply(out: OutStream) =>
    let only: BareNeedsMake = OnlyBareNeedsMake
    let a: (BareNeedsMake & BareTakesAny) = BareBoth
    out.print("bare: " + a.f[U8]().string())

class Holder[A]
  let _a: A
  new create(a: A) => _a = consume a

trait ViewNeedsName
  fun f[B: Named ref](b: B): String

trait ViewTakesHolder
  fun f[B: Holder[this->String ref] ref](b: B): String

class OnlyViewNeedsName is ViewNeedsName
  fun f[B: Named ref](b: B): String => b.name()

class ViewBoth is (ViewNeedsName & ViewTakesHolder)
  fun f[B: (Named ref | Holder[this->String ref] ref)](b: B): String =>
    "ViewBoth"

primitive View
  // The constraint with `this` accepts the type argument only when the receiver
  // is a val.
  fun apply(out: OutStream) =>
    let only: ViewNeedsName = OnlyViewNeedsName
    let a: (ViewTakesHolder val & ViewNeedsName val) =
      recover val ViewBoth end
    out.print("view: " + a.f[Holder[String val] ref](Holder[String val]("")))

trait tag SendNeedsMake
  be f[A: Make val](out: OutStream)

trait tag SendTakesAny
  be f[A: Any val](out: OutStream)

actor OnlySendNeedsMake is SendNeedsMake
  be f[A: Make val](out: OutStream) => A.create()

actor SendBoth is (SendNeedsMake & SendTakesAny)
  be f[A: Any val](out: OutStream) => out.print("behavior: SendBoth")

trait val NestedDefault
  fun f[A: Named val](a: A): String => a.name()

trait val NestedAbstract
  fun f[A: Named val](a: A): String

trait val NestedTakesAny
  fun f[A: Any val](a: A): String

type NestedAlias is (NestedDefault & NestedAbstract)

class val NestedBoth is (NestedDefault & NestedAbstract & NestedTakesAny)
  fun f[A: Any val](a: A): String => "NestedBoth"

interface val NoName
  fun o(): U8 => 1

type NestedNoMethod is (NestedAbstract & NoName)

class val OnlyNoMethod is NestedAbstract
  fun f[A: Named val](a: A): String => a.name()
  fun o(): U8 => 2

class val NoMethodBoth is (NestedAbstract & NestedTakesAny)
  fun f[A: Any val](a: A): String => "NoMethodBoth"
  fun o(): U8 => 3

primitive Nested
  // Only a default body is invalid for the type argument, in an intersection
  // inside the intersection.
  fun apply(out: OutStream) =>
    let a: (NestedAlias & NestedTakesAny) = NestedBoth
    out.print("nested: " + a.f[U8](1))

  fun no_method(out: OutStream) =>
    // One member of the inner intersection doesn't have the method.
    let only: NestedNoMethod = OnlyNoMethod
    let a: (NestedNoMethod & NestedTakesAny) = NoMethodBoth
    out.print("no method: " + a.f[U8](1))

type Tree is (U8 | Array[Tree] val)

trait val TreeNeedsName
  fun f[A: Named val](a: A): String

trait val TreeTakesTree
  fun f[A: Tree](a: A): String

class val OnlyTreeNeedsName is TreeNeedsName
  fun f[A: Named val](a: A): String => a.name()

class val TreeBoth is (TreeNeedsName & TreeTakesTree)
  fun f[A: (Named val | Tree)](a: A): String => "TreeBoth"

primitive RecursiveAlias
  fun apply(out: OutStream) =>
    let only: TreeNeedsName = OnlyTreeNeedsName
    let a: (TreeTakesTree & TreeNeedsName) = TreeBoth
    out.print("recursive alias: " + a.f[U8](1))

class val Four[A: Any val, B: Any val, C: Any val, D: Any val]

type Large0 is U8
type Large1 is Four[Large0, Large0, Large0, Large0]
type Large2 is Four[Large1, Large1, Large1, Large1]
type Large3 is Four[Large2, Large2, Large2, Large2]
type Large4 is Four[Large3, Large3, Large3, Large3]
type Large5 is Four[Large4, Large4, Large4, Large4]
type Large6 is Four[Large5, Large5, Large5, Large5]
type Large7 is Four[Large6, Large6, Large6, Large6]
type Large8 is Four[Large7, Large7, Large7, Large7]
type Large9 is Four[Large8, Large8, Large8, Large8]
type Large10 is Four[Large9, Large9, Large9, Large9]
type Large11 is Four[Large10, Large10, Large10, Large10]
type Large12 is Four[Large11, Large11, Large11, Large11]

trait val LargeNeedsAlias
  fun f[A: Large12](a: A): String

trait val LargeTakesAny
  fun f[A: Any val](a: A): String

class val LargeBoth is (LargeNeedsAlias & LargeTakesAny)
  fun f[A: Any val](a: A): String => "LargeBoth"

primitive LargeAlias
  // The constraint stands for a type with millions of type arguments. ponyc
  // must not go through all of them.
  fun apply(out: OutStream) =>
    let a: (LargeNeedsAlias & LargeTakesAny) = LargeBoth
    out.print("large alias: " + a.f[U8](1))

trait val SecondNeedsName
  fun f[A: Any val, B: Named val](b: B): String

trait val SecondTakesAny
  fun f[A: Any val, B: Any val](b: B): String

class val OnlySecondNeedsName is SecondNeedsName
  fun f[A: Any val, B: Named val](b: B): String => b.name()

class val SecondBoth is (SecondNeedsName & SecondTakesAny)
  fun f[A: Any val, B: Any val](b: B): String => "SecondBoth"

primitive Second
  fun apply(out: OutStream) =>
    let only: SecondNeedsName = OnlySecondNeedsName
    let a: (SecondNeedsName & SecondTakesAny) = SecondBoth
    out.print("second type argument: " + a.f[U8, U8](1))

class val Wrap[X]
  new val create() => None

type Small is (U8 | U16)

trait val WrapTakesX[X: Any val]
  fun f[A: X](): String

trait val WrapTakesAny
  fun f[A: Any val](): String

class val OnlyWrap is WrapTakesX[Wrap[String iso] val]
  fun f[A: Wrap[String iso] val](): String => A.create(); "OnlyWrap"

class val WrapBoth is (WrapTakesX[Wrap[String iso] val] & WrapTakesAny)
  fun f[A: Any val](): String => "WrapBoth"

trait val SmallNeedsWrap
  fun f[A: Wrap[Small] val](): String

class val OnlySmall is SmallNeedsWrap
  fun f[A: Wrap[Small] val](): String => A.create(); "OnlySmall"

class val SmallBoth is (SmallNeedsWrap & WrapTakesAny)
  fun f[A: Any val](): String => "SmallBoth"

trait val DefaultNeedsWrap
  fun f[A: Wrap[String iso] val](): String => A.create(); "DefaultNeedsWrap"

class val DefaultNeedsWrapBoth is (DefaultNeedsWrap & WrapTakesAny)
  fun f[A: Any val](): String => "DefaultNeedsWrapBoth"

primitive ConcreteTypeArgument
  // A member's method accepts only a type argument that has a constructor.
  fun union(out: OutStream) =>
    let only: NeedsMake = OnlyNeedsMake
    let a: (NeedsMake & TakesAny) = Both
    out.print("union: " + a.f[(U8 | U16)]() + " " + only.f[Both]())

  // Only the default body of the member's method needs a constructor.
  fun default_body(out: OutStream) =>
    let a: (DefaultNeedsWrap & WrapTakesAny) = DefaultNeedsWrapBoth
    out.print("default body with constructor: " + a.f[Named]())

  // The member's method can be called without a constructor, but the method of
  // a class that implements only that member can't.
  fun only_in_class(out: OutStream) =>
    let only: WrapTakesX[Wrap[String iso] val] = OnlyWrap
    let a: (WrapTakesX[Wrap[String iso] val] & WrapTakesAny) = WrapBoth
    out.print("only in class: " + a.f[Named]() + " " +
      only.f[Wrap[String iso] val]())

  // The constraint has an alias in its type argument.
  fun alias_argument(out: OutStream) =>
    let only: SmallNeedsWrap = OnlySmall
    let a: (SmallNeedsWrap & WrapTakesAny) = SmallBoth
    out.print("alias argument: " + a.f[U8]() + " " + only.f[Wrap[Small] val]())

actor Main
  new create(env: Env) =>
    Constructor(env.out)
    Constructor.partial_application(env.out)
    Default(env.out)
    Alias(env.out)
    Bare(env.out)
    View(env.out)
    Second(env.out)
    Nested(env.out)
    Nested.no_method(env.out)
    ConcreteTypeArgument.union(env.out)
    ConcreteTypeArgument.default_body(env.out)
    ConcreteTypeArgument.only_in_class(env.out)
    ConcreteTypeArgument.alias_argument(env.out)
    RecursiveAlias(env.out)
    LargeAlias(env.out)

    let only: SendNeedsMake = OnlySendNeedsMake
    let a: (SendNeedsMake & SendTakesAny) = SendBoth
    a.f[U8](env.out)
