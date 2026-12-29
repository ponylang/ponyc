primitive IR01P
  fun f[A: (U8 | F32)](a: A): String =>
    (iftype A <: F32 then a else 1.5 end).string()

primitive IR01Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-else-float-literal-has-the-then-branch-type", IR01P.f[U8](3))
    out.push("iftype-else-float-literal-has-the-then-branch-type", IR01P.f[F32](2.5))

trait IR02T
class IR02C1 is IR02T
class IR02C2 is IR02T

primitive IR02Run
  fun apply(out: _SyncOut) =>
    foo[IR02C2](IR02C2, out)

  fun foo[A: IR02T](x: A, out: _SyncOut) =>
    iftype A <: IR02C1 then
      None
    elseif A <: IR02C2 then
      out.exit("iftype-else-if-true", 1)
    end

trait IR03T
class IR03C is IR03T

primitive IR03Run
  fun apply(out: _SyncOut) =>
    foo[IR03T](IR03C, out)

  fun foo[A: IR03T](x: A, out: _SyncOut) =>
    iftype A <: IR03C then
      None
    else
      out.exit("iftype-false", 1)
    end

primitive IR04Run
  fun apply(out: _SyncOut) =>
    let forward: IR04TForward[String] = IR04Forward[String]
    show(out, IR04Forward[String].f[String, String](), forward.f[String, String]())

    let backward: IR04TBackward[String] = IR04Backward[String]
    show(out, IR04Backward[String].f[String, String](),
      backward.f[String, String]())

    let through: IR04TThrough[String] = IR04Through[String]
    show(out, IR04Through[String].f[String, String](), through.f[String, String]())

    let union: IR04TInUnion[String] = IR04InUnion[String]
    show(out, IR04InUnion[String].f[String, String](), union.f[String, String]())

    let right: IR04TRightSide[String, String] = IR04RightSide[String, String]
    show(out, IR04RightSide[String, String].f[String, String](),
      right.f[String, String]())

    let argument: IR04TInArgument[U8, Array[U8] val] = IR04InArgument[U8, Array[U8] val]
    show(out, IR04InArgument[U8, Array[U8] val].f[U8, U8](), argument.f[U8, U8]())

    let other: IR04TForward[U8] = IR04Forward[U8]
    show(out, IR04Forward[U8].f[U8, U8](), other.f[U8, U8]())

    let mutual: IR04Swapped[U8, U8] = IR04Mutual[U8, U8]
    show(out, IR04Mutual[U8, U8].f[U8, U8](), mutual.f[U8, U8]())

    let mutual_string: IR04Swapped[String, String] = IR04Mutual[String, String]
    show(out, IR04Mutual[String, String].f[String, String](),
      mutual_string.f[String, String]())

    let aliased: IR04TAliased = IR04Aliased
    show(out, IR04Aliased.f[IR04Circle iso, IR04Circle iso](),
      aliased.f[IR04Circle iso, IR04Circle iso]())

    let no_body: IR04TNoBody[U8] = IR04NoBody[U8]
    show(out, IR04NoBody[U8].f[U8](), no_body.f[U8]())

    let two_sets: IR04TTwoSets[U8, U16] = IR04TwoSets[U8]
    show(out, IR04TwoSets[U8].f[U8](), two_sets.f[U8]())

  fun show(out: _SyncOut, direct: U8, through_trait: U8) =>
    out.push("iftype-guard-clauses-on-related-type-parameters", direct.string() + " " + through_trait.string())

trait val IR04TForward[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: Stringable val and X <: String => 1

class val IR04Forward[P: Any val] is IR04TForward[P]

trait val IR04TBackward[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype X <: String and P <: Stringable val => 1

class val IR04Backward[P: Any val] is IR04TBackward[P]

trait val IR04TThrough[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype Y <: String and P <: Stringable val => 1

class val IR04Through[P: Any val] is IR04TThrough[P]

trait val IR04TInUnion[P: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8 iftype P <: (U8 | String) and X <: String => 1

class val IR04InUnion[P: Any val] is IR04TInUnion[P]

trait val IR04TRightSide[P: Any val, Q: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8
    iftype P <: Q and X <: String and Q <: Stringable val
  =>
    1

class val IR04RightSide[P: Any val, Q: Any val] is IR04TRightSide[P, Q]

trait val IR04TInArgument[P: Any val, Q: Any val]
  fun f[X: P, Y: X](): U8 => 0
  fun f[X: P, Y: X](): U8
    iftype Q <: Array[X] val and P <: Stringable val and X <: U8
  =>
    1

class val IR04InArgument[P: Any val, Q: Any val] is IR04TInArgument[P, Q]

trait val IR04TMutual[A: Any val, B: Any val, D: Any val, E: Any val]
  fun f[X: A, Y: E](): U8 => 0
  fun f[X: A, Y: E](): U8 iftype A <: B and D <: E => 1

trait val IR04Swapped[P: Any val, Q: Any val] is IR04TMutual[P, Q, Q, P]

class val IR04Mutual[P: Any val, Q: Any val] is IR04Swapped[P, Q]

trait IR04Shape
class IR04Circle is IR04Shape

trait val IR04TAliased
  fun f[X: Any iso, Y: X](): U8 => 0
  fun f[X: Any iso, Y: X](): U8
    iftype X! <: IR04Circle tag and Y <: IR04Shape iso
  =>
    1

class val IR04Aliased is IR04TAliased

trait val IR04TNoBody[P: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String

class val IR04NoBody[P: Any val] is IR04TNoBody[P]

trait val IR04TTwoSets[P: Any val, A: Any val]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: U8 and X <: String => 1

class val IR04TwoSets[P: Any val] is (IR04TTwoSets[P, U8] & IR04TTwoSets[P, U16])
  fun f[X: P](): U8 => 2

trait IR05T[A: Any val]
  fun f(a: A): String =>
    let o = object
      fun g(x: A): String => "plain"
      fun g(x: A): String iftype A <: Stringable val => x.string()
    end
    let p = object tag
      be k[X: Any val](x: X) => None
      be k[X: Any val](x: X)
        iftype (A, X) <: (Stringable val, Stringable val)
      =>
        None
    end
    p.k[U8](1)
    o.g(a)

class IR05C is IR05T[U8]
  new create() => None

primitive IR05Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-guard-in-trait-literal", IR05C.f(2))

interface val IR07Bits
  fun popcount(): U8

interface IR07Show
  fun show_ir07(): String

class val IR07Inc[B: IR07Bits] is IR07Show
  let _b: B
  new val create(b: B) => _b = b
  fun show_ir07(): String => _b.popcount().string()

type IR07IncA[X: IR07Bits] is IR07Inc[X] val

class val IR07Plain[B: Stringable val] is IR07Show
  let _b: B
  new val create(b: B) => _b = b
  fun show_ir07(): String => _b.string()

primitive IR07P
  fun make[B: Stringable val](b: B): String =>
    let w =
      iftype B <: U8 then
        let i: IR07IncA[B] = IR07Inc[B](b)
        i
      else
        IR07Plain[B](b)
      end
    w.show_ir07()

primitive IR07Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-alias-written-as-provided-type", IR07P.make[U8](31))
    out.push("iftype-result-alias-written-as-provided-type", IR07P.make[String]("x"))

primitive IR08P
primitive IR08Show
  fun apply[T: Stringable val](t: T): String => t.string()
class IR08Foo[A: Any val]
  new create() => None
  fun f(x: A): String =>
    let v = iftype A <: Stringable val then x else "s" end
    IR08Show(v)
primitive IR08Run
  fun apply(out: _SyncOut) => out.push("iftype-result-as-inferred-type-argument", IR08Foo[IR08P].f(IR08P))

interface val IR09Bits
  fun popcount(): U8

interface IR09Show
  fun show_ir09(): String

class val IR09Inc[B: IR09Bits] is IR09Show
  let _b: B
  new val create(b: B) => _b = b
  fun show_ir09(): String => _b.popcount().string()

class val IR09Plain[B: Stringable val] is IR09Show
  let _b: B
  new val create(b: B) => _b = b
  fun show_ir09(): String => _b.string()

primitive IR09P
  fun make[B: Stringable val](b: B): IR09Show val =>
    iftype B <: U8 then
      IR09Inc[B](b)
    else
      IR09Plain[B](b)
    end

primitive IR09Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-class-written-as-provided-type", IR09P.make[U8](31).show_ir09())
    out.push("iftype-result-class-written-as-provided-type", IR09P.make[String]("x").show_ir09())

trait val IR10Bar
  fun bar(): String

class val IR10Baz is IR10Bar
  new val create() => None
  fun bar(): String => "baz"

class val IR10C1
  new val create() => None

class val IR10C2 is IR10Bar
  new val create() => None
  fun bar(): String => "c2"

primitive IR10P
  fun f[A: Any val](a: A): String =>
    let w = iftype A <: IR10Bar then a else IR10Baz end
    w.bar()

primitive IR10Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-has-the-condition-type", IR10P.f[IR10C1](IR10C1))
    out.push("iftype-result-has-the-condition-type", IR10P.f[IR10C2](IR10C2))
    out.push("iftype-result-has-the-condition-type", IR10P.f[U8](1))

primitive IR11P
  fun f[A: Any iso](a: A): String =>
    let t: (Stringable iso, U8) =
      (iftype A <: Stringable iso then consume a else recover String end end, 1)
    (let s, let n) = consume t
    s.string()

primitive IR11Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-keeps-an-ephemeral-iso", IR11P.f[String iso](recover String.>append("x") end))

primitive IR12P
  fun f[A: (U8 | F32)](a: A): String =>
    let l =
      iftype A <: U8 then
        {()(a): String => (a + 1).string()}
      else
        {(): String => "f"}
      end
    l()
primitive IR12Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-lambda-capture-on-numeric-narrowing", IR12P.f[U8](1))
    out.push("iftype-result-lambda-capture-on-numeric-narrowing", IR12P.f[F32](1.5))

trait val IR13Bar
  fun bar(): String
class val IR13Baz is IR13Bar
  new val create() => None
  fun bar(): String => "baz"
class val IR13C1
  new val create() => None
primitive IR13P
  fun f[A: Any val](a: A): String =>
    let l =
      iftype A <: IR13Bar then
        {()(a): String => a.bar()}
      else
        {(): String => "no"}
      end
    l()
primitive IR13Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-lambda-captures-narrowed-value", IR13P.f[IR13Baz](IR13Baz))
    out.push("iftype-result-lambda-captures-narrowed-value", IR13P.f[IR13C1](IR13C1))
    out.push("iftype-result-lambda-captures-narrowed-value", IR13P.f[U8](1))

type IR14Pair[X] is (X, X)

class val IR14Q
  new val create() => None

primitive IR14P
  fun f[A: Any val](a: A): String =>
    let p: IR14Pair[IR14Pair[A]] = ((a, a), (a, a))
    let r = iftype A <: Stringable val then p else return "no" end
    r._1._1.string()

primitive IR14Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-nested-alias", IR14P.f[String]("x"))
    out.push("iftype-result-nested-alias", IR14P.f[IR14Q](IR14Q))

interface IR15Show
  fun show_ir15(): String

primitive IR15P
  fun make[B: Stringable val](b: B): IR15Show val =>
    iftype B <: U8 then
      object val is IR15Show
        fun show_ir15(): String => (b + 1).string()
      end
    else
      object val is IR15Show
        fun show_ir15(): String => b.string()
      end
    end

primitive IR15Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-object-literal-captures-narrowed-value", IR15P.make[U8](4).show_ir15())
    out.push("iftype-result-object-literal-captures-narrowed-value", IR15P.make[String]("x").show_ir15())

trait val IR16Bar
  fun bar(): String
class val IR16Baz is IR16Bar
  new val create() => None
  fun bar(): String => "baz"
interface val IR16Get
  fun get_ir16(): String
primitive IR16P
  fun f[A: Any val](a: A): String =>
    let o = iftype A <: IR16Bar then
      object val is IR16Get
        let x: IR16Bar = a
        fun get_ir16(): String => x.bar()
      end
    else
      object val is IR16Get
        fun get_ir16(): String => "no"
      end
    end
    o.get_ir16()
primitive IR16Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-object-literal-field-of-narrowed-type", IR16P.f[IR16Baz](IR16Baz))
    out.push("iftype-result-object-literal-field-of-narrowed-type", IR16P.f[String]("s"))

trait val IR17Bar
  fun bar(): String
class val IR17Baz is IR17Bar
  new val create() => None
  fun bar(): String => "baz"
primitive IR17P
  fun f[A: Any val](a: A): String =>
    let g =
      iftype A <: IR17Bar then a~bar() else {(): String => "no"} end
    g()
primitive IR17Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-partial-application-of-narrowed-value", IR17P.f[IR17Baz](IR17Baz))
    out.push("iftype-result-partial-application-of-narrowed-value", IR17P.f[String]("s"))

trait val IR18Bar
  fun bar(): String

trait val IR18Qux
  fun qux(): String

trait val IR18Foo
  fun foo(): String

class val IR18Baz is (IR18Bar & IR18Qux & IR18Foo)
  new val create() => None
  fun bar(): String => "bar"
  fun qux(): String => "qux"
  fun foo(): String => "foo"

class IR18Holder[A: Any #read]
  let _a: A
  new create(a: A) => _a = a
  fun f(): String =>
    let w = iftype A <: Stringable #read then _a else "x" end
    w.string()

primitive IR18P
  fun t[A: Any val, B: Any val](a: A, b: B): String =>
    let w = iftype (A, B) <: (IR18Bar, IR18Qux) then b else IR18Baz end
    w.qux()

  fun c[A: IR18Foo val](a: A, b: IR18Foo val): String =>
    let x: IR18Foo val = iftype A <: IR18Bar val then a else b end
    x.foo()

primitive IR18Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-result-rewrite-positions", IR18Holder[String box]("s").f())
    out.push("iftype-result-rewrite-positions", IR18P.t[IR18Baz, IR18Baz](IR18Baz, IR18Baz))
    out.push("iftype-result-rewrite-positions", IR18P.t[U8, IR18Baz](1, IR18Baz))
    out.push("iftype-result-rewrite-positions", IR18P.c[IR18Baz](IR18Baz, IR18Baz))

class IR19MyBox[A]
  new create() => None

  fun clone(): IR19MyBox[A]^ =>
    iftype A <: Any val then
      recover iso IR19MyBox[A].create() end
    else
      IR19MyBox[A].create()
    end

  fun clone_share(): IR19MyBox[A]^ =>
    iftype A <: Any #share then
      recover iso IR19MyBox[A].create() end
    else
      IR19MyBox[A].create()
    end

primitive IR19Run
  fun apply(out: _SyncOut) =>
    let a = IR19MyBox[String val].create()
    a.clone()
    a.clone_share()
    let b = IR19MyBox[U32].create()
    b.clone()
    b.clone_share()
    let c = IR19MyBox[String ref].create()
    c.clone()
    c.clone_share()
    out.exit("iftype-return-generic-container-cap-narrowing", 1)

class val IR20Foo
class val IR20Bar

type IR20FooBar is (IR20Foo | IR20Bar)

type IR20Nums is (F64 | I64)

type IR20Nums3 is (F64 | I64 | U32)

primitive IR20Helper
  fun test_class[J: IR20FooBar val](): J ? =>
    iftype J <: IR20Foo val then recover IR20Foo end
    elseif J <: IR20Bar val then recover IR20Bar end
    else error
    end

  fun test_num[J: IR20Nums val](): J ? =>
    iftype J <: F64 val then F64(42)
    elseif J <: I64 val then I64(42)
    else error
    end

  fun test_return[J: IR20FooBar val](): J ? =>
    iftype J <: IR20Foo val then return recover IR20Foo end
    elseif J <: IR20Bar val then return recover IR20Bar end
    end
    error

  fun test_return_num[J: IR20Nums val](): J ? =>
    iftype J <: F64 val then return F64(99)
    elseif J <: I64 val then return I64(99)
    end
    error

  fun test_nested[J: IR20FooBar val](): J ? =>
    iftype J <: IR20FooBar val then
      iftype J <: IR20Foo val then recover IR20Foo end
      elseif J <: IR20Bar val then recover IR20Bar end
      else error
      end
    else error
    end

  fun test_nested_return[J: IR20FooBar val](): J ? =>
    iftype J <: IR20FooBar val then
      iftype J <: IR20Foo val then return recover IR20Foo end
      elseif J <: IR20Bar val then return recover IR20Bar end
      end
    end
    error

  fun test_three_nums[J: IR20Nums3 val](): J ? =>
    iftype J <: F64 val then F64(1)
    elseif J <: I64 val then I64(2)
    elseif J <: U32 val then U32(3)
    else error
    end

primitive IR20Run
  fun apply(out: _SyncOut) =>
    try
      let f: IR20Foo = IR20Helper.test_class[IR20Foo]()?
      let b: IR20Bar = IR20Helper.test_class[IR20Bar]()?
      let x: F64 = IR20Helper.test_num[F64]()?
      let y: I64 = IR20Helper.test_num[I64]()?
      let f2: IR20Foo = IR20Helper.test_return[IR20Foo]()?
      let b2: IR20Bar = IR20Helper.test_return[IR20Bar]()?
      let x2: F64 = IR20Helper.test_return_num[F64]()?
      let y2: I64 = IR20Helper.test_return_num[I64]()?
      let f3: IR20Foo = IR20Helper.test_nested[IR20Foo]()?
      let b3: IR20Bar = IR20Helper.test_nested[IR20Bar]()?
      let f4: IR20Foo = IR20Helper.test_nested_return[IR20Foo]()?
      let b4: IR20Bar = IR20Helper.test_nested_return[IR20Bar]()?
      let n1: F64 = IR20Helper.test_three_nums[F64]()?
      let n2: I64 = IR20Helper.test_three_nums[I64]()?
      let n3: U32 = IR20Helper.test_three_nums[U32]()?
      out.exit("iftype-return-typeparam", 1)
    end

trait IR21T
class IR21C is IR21T

primitive IR21Run
  fun apply(out: _SyncOut) =>
    foo[IR21C](IR21C, out)

  fun foo[A: IR21T](x: A, out: _SyncOut) =>
    iftype A <: IR21C then
      out.exit("iftype-true", 1)
    end

class IR22E
  new iso create() => None

trait IR22T[P: IR22E #read]
  fun f[X: P](): U8 => 0
  fun f[X: P](): U8 iftype P <: IR22E box and X <: IR22E val

interface IR22J
  fun f[X: IR22E #read](): U8

class IR22Both is IR22T[IR22E box]
  fun f[X: IR22E #read](): U8 => 7

// This isn't an IR22J. Its method can't take the type argument of the call on
// the intersection, which would select the specialization without a body.
class IR22OnlyT[P: IR22E #read] is IR22T[P]

trait IR22Base[P: IR22E #read]
  fun f[X: P](): (U8 | U16) => U8(0)
  fun f[X: P](): U16 iftype P <: IR22E val => U16(1)
  fun f[X: P](): U8 iftype X <: IR22E #read => U8(2)

// With an iso type argument, neither guard holds. So the call selects the
// default method, and its result isn't one that IR22AnyJ's method can have.
trait IR22Derived[P: IR22E #read] is IR22Base[P]

interface IR22AnyJ
  fun f[X: IR22E #any](): U8

class IR22BothDerived is IR22Derived[IR22E box]
  fun f[X: IR22E #any](): U8 => 8

class IR22OnlyDerived[P: IR22E #read] is IR22Derived[P]

// Calls with one type argument on two intersections. Each class is in one of
// them. When `A` is an iso, `val->A!` is a val, which isn't in the constraint
// tag. But the calls are valid, so the classes need their methods.
trait IR22Shared
  fun f[X: IR22E tag](): U8

interface IR22Left
  fun f[X: IR22E tag](): U8
  fun left(): U8

interface IR22Right
  fun f[X: IR22E tag](): U8
  fun right(): U8

class IR22InLeft is IR22Shared
  fun f[X: IR22E tag](): U8 => 3
  fun left(): U8 => 30

class IR22InRight is IR22Shared
  fun f[X: IR22E tag](): U8 => 4
  fun right(): U8 => 40

primitive IR22Run
  fun apply(out: _SyncOut) =>
    let only: IR22T[IR22E box] = IR22OnlyT[IR22E box]
    let both: (IR22T[IR22E box] & IR22J) = IR22Both
    out.push("iftype-guard-for-type-outside-intersection",
      only.f[IR22E box]().string() + ", " + both.f[IR22E val]().string())

    let only_derived: IR22Derived[IR22E box] = IR22OnlyDerived[IR22E box]
    let both_derived: (IR22Derived[IR22E box] & IR22AnyJ) = IR22BothDerived
    out.push("iftype-guard-for-type-outside-intersection",
      only_derived.f[IR22E box]().string() + ", " +
      both_derived.f[IR22E iso]().string())

    out.push("type-argument-for-two-intersections",
      from_left[IR22E iso](IR22InLeft).string() + ", " +
      from_right[IR22E iso](IR22InRight).string())

  fun from_left[A: IR22E iso](x: (IR22Shared & IR22Left)): U8 =>
    x.f[val->A!]()

  fun from_right[A: IR22E iso](x: (IR22Shared & IR22Right)): U8 =>
    x.f[val->A!]()
