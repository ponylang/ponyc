interface CI01I
  fun iso i_ci01(): (U8 | None)
  fun trn t_ci01(): (U8 | None)

class CI01C
  new create() => None
  fun tag i_ci01(): U8 => 7
  fun tag t_ci01(): U8 => 8

primitive CI01Run
  fun apply(out: _SyncOut) =>
    let x: CI01I iso = recover iso CI01C end
    out.push("call-interface-iso-fun-class-tag-fun", (consume x).i_ci01().string())
    let y: CI01I trn = recover trn CI01C end
    out.push("call-interface-iso-fun-class-tag-fun", (consume y).t_ci01().string())

class CI02X
interface CI02I1
  fun f_ci02[B: CI02X tag](x: B): String
interface CI02I2
  fun f_ci02[B: CI02X val](x: B): String
class CI02Both
  fun f_ci02[B: CI02X #share](x: B): String => "both"
class CI02Only2
  fun f_ci02[B: CI02X val](x: B): String => CI02Deep.f_ci02[B](3)
primitive CI02Deep
  fun f_ci02[A](n: U32): String => if n == 0 then "end" else f_ci02[Array[A]](n - 1) end
primitive CI02R[A: CI02X iso]
  fun go(x: (CI02I1 & CI02I2), a: A!): String => x.f_ci02[A!](a)
primitive CI02Run
  fun apply(out: _SyncOut) =>
    let o: CI02I2 = CI02Only2
    out.push("call-intersection-generic-aliased-type-argument", CI02R[CI02X iso].go(CI02Both, CI02X))

trait val CI03Sums
  fun f[A: Array[U8] #read](a: A): U8 =>
    var total: U8 = 0
    for x in a.values() do total = total + x end
    total

trait val CI03TakesTag
  fun f[A: Array[U8] #any](a: A): U8

type CI03Tag is Array[U8] tag

class val CI03OnlySums is CI03Sums

class val CI03Both is (CI03TakesTag & CI03Sums)
  fun f[A: Array[U8] #any](a: A): U8 => 7

primitive CI03Consumes
  fun apply[A: Array[U8] #any](a: A, both: (CI03TakesTag & CI03Sums)): U8 =>
    both.f[A](consume a)

primitive CI03Run
  fun apply(out: _SyncOut) =>
    let only: CI03Sums = CI03OnlySums
    let both: (CI03TakesTag & CI03Sums) = CI03Both
    out.push("call-intersection-generic-capability-of-type-argument", only.f[Array[U8]]([1; 2]).string())
    out.push("call-intersection-generic-capability-of-type-argument", both.f[Array[U8] tag](Array[U8]).string())
    out.push("call-intersection-generic-capability-of-type-argument", CI03Consumes[Array[U8] tag](Array[U8], both).string())
    out.push("call-intersection-generic-capability-of-type-argument", both.f[CI03Tag](Array[U8]).string())

interface CI04Maker[A]
  fun make_ci04(): A^

trait CI04NeedsMaker
  fun f[B: CI04Maker[this->String ref] ref](b: B): String

trait CI04TakesAny
  fun f[B: Any ref](b: B): String

class CI04OnlyNeedsMaker is CI04NeedsMaker
  fun f[B: CI04Maker[this->String ref] ref](b: B): String =>
    b.make_ci04()
    "OnlyNeedsMaker"

class CI04Both is (CI04NeedsMaker & CI04TakesAny)
  fun f[B: Any ref](b: B): String => "both"

primitive CI04Run
  fun apply(out: _SyncOut) =>
    let only: CI04NeedsMaker = CI04OnlyNeedsMaker
    let both: (CI04NeedsMaker & CI04TakesAny) = CI04Both
    out.push("call-intersection-generic-constraint-with-this", both.f[Array[U8] ref](Array[U8]))

interface val CI05Named
  fun name_ci05(): String

trait val CI05TakesNamed[X]
  fun f[A: CI05Named](a: A): String

trait val CI05TakesAny
  fun f[A: Any #any](a: A): String

class val CI05OnlyNamed[X] is CI05TakesNamed[X]
  fun f[A: CI05Named](a: A): String => a.name_ci05()

class val CI05Both[X] is (CI05TakesNamed[X] & CI05TakesAny)
  fun f[A: Any #any](a: A): String => "both"

type CI05Five is Array[(U8 iso, U16 iso, U32 iso, U64 iso, I8 iso)]
type CI05Tree is (U8 | Array[CI05Tree] iso)

primitive CI05Dog
  fun name_ci05(): String => "dog"

primitive CI05Calls[X]
  fun apply(out: _SyncOut) =>
    let only: CI05TakesNamed[X] = CI05OnlyNamed[X]
    let both: (CI05TakesNamed[X] & CI05TakesAny) = CI05Both[X]
    out.push("call-intersection-generic-iso-in-receiver", only.f[CI05Dog](CI05Dog))
    out.push("call-intersection-generic-iso-in-receiver", both.f[U8](1))

primitive CI05Run
  fun apply(out: _SyncOut) =>
    CI05Calls[CI05Five val](out)
    CI05Calls[Array[CI05Tree] val](out)

interface val CI06Named
  fun name_ci06(): String

trait val CI06TakesNamed
  fun f[A: CI06Named](): String

trait val CI06TakesAny
  fun f[A: Any #any](): String

class val CI06OnlyNamed is CI06TakesNamed
  let _a: (CI06Named | None)

  new val create(a: (CI06Named | None)) => _a = a

  fun f[A: CI06Named](): String =>
    match _a
    | let a: A => a.name_ci06()
    else
      "OnlyNamed"
    end

class val CI06Both is (CI06TakesNamed & CI06TakesAny)
  fun f[A: Any #any](): String => "both"

class CI06Holder[A: #any*]

type CI06Strings is Array[String iso]

primitive CI06Run
  fun apply(out: _SyncOut) =>
    let only: CI06TakesNamed = CI06OnlyNamed(None)
    let both: (CI06TakesNamed & CI06TakesAny) = CI06Both
    out.push("call-intersection-generic-iso-in-type-argument", both.f[Array[String iso] val]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[CI06Holder[String iso^] val]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[Array[String trn] val]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[Array[Array[String iso] iso] val]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[CI06Strings val]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[(Array[String iso] val | Array[U8 iso] val)]())
    out.push("call-intersection-generic-iso-in-type-argument", both.f[Array[(U8 iso, U16 trn, U32 iso, U64 iso)] val]())

type CI07Tree is (U8 | Array[CI07Tree] val)
type CI07Left is (U8 | Array[CI07Right] val)
type CI07Right is (U16 | Array[CI07Left] val)
type CI07List[A: Any val] is (A | Array[CI07List[A]] val)

interface val CI07Named
  fun name_ci07(): String

trait val CI07TakesNamed
  fun f[A: CI07Named](a: A): String

trait val CI07TakesAny
  fun f[A: Any val](a: A): String

class val CI07OnlyNamed is CI07TakesNamed
  fun f[A: CI07Named](a: A): String => a.name_ci07()

class val CI07Both is (CI07TakesNamed & CI07TakesAny)
  fun f[A: Any val](a: A): String => "both"

primitive CI07Run
  fun apply(out: _SyncOut) =>
    let only: CI07TakesNamed = CI07OnlyNamed
    let both: (CI07TakesNamed & CI07TakesAny) = CI07Both
    out.push("call-intersection-generic-recursive-type-argument", both.f[CI07Tree](U8(1)))
    out.push("call-intersection-generic-recursive-type-argument", both.f[CI07Left](U8(1)))
    out.push("call-intersection-generic-recursive-type-argument", both.f[CI07List[U8]](U8(1)))
    out.push("call-intersection-generic-recursive-type-argument", both.f[Array[CI07Tree] val](recover val Array[CI07Tree] end))

class val CI08Wrap[X: #any*]
  new val create() => None

interface CI08Named
  fun name_ci08(): String

interface CI08Source[X: Any #any*]
  fun ref get_ci08(): X ?

class CI08StringSource
  new create() => None
  fun ref get_ci08(): String iso ? => error

interface val CI08ConstraintTakesSource[X: Any #any]
  fun k_ci08[T: CI08Source[X] ref](t: T): String
  fun g_ci08(): (CI08Wrap[X] | None)

interface val CI08ConstraintNeedsName
  fun k_ci08[T: CI08Named ref](t: T): String
  fun h_ci08(): U32

class val CI08ConstraintBoth[X: Any #any*]
  new val create() => None
  fun k_ci08[T: (CI08Source[X] ref | CI08Named ref)](t: T): String => "ran"
  fun g_ci08(): (CI08Wrap[X] | None) => None
  fun h_ci08(): U32 => 1

primitive CI08Constraint
  fun apply(): String =>
    first(CI08ConstraintBoth[String iso^])
    second()

  fun first(x: CI08ConstraintBoth[String iso^]): U32 => x.h_ci08()

  fun second(): String =>
    let i: (CI08ConstraintTakesSource[String iso] & CI08ConstraintNeedsName) =
      CI08ConstraintBoth[String iso]
    i.k_ci08[CI08StringSource](CI08StringSource)

interface val CI08HasWrap
  fun wrap_ci08(): CI08Wrap[String iso^]

class val CI08Wrapped[X: #any*]
  new val create() => None
  fun wrap_ci08(): CI08Wrap[X] => CI08Wrap[X]

interface val CI08ArgumentTakesWrapped[X: #any*]
  fun k_ci08[T: CI08Wrapped[X] val](t: T): String
  fun g_ci08(): (CI08Wrap[X] | None)

interface val CI08ArgumentNeedsName
  fun k_ci08[T: CI08Named val](t: T): String
  fun i_ci08(): U32

class val CI08ArgumentBoth
  new val create() => None
  fun k_ci08[T: (CI08HasWrap | CI08Named val)](t: T): String => "ran"
  fun g_ci08(): (CI08Wrap[String iso^] | None) => None
  fun i_ci08(): U32 => 1

primitive CI08Argument
  fun apply(): String =>
    first(None)
    second()

  fun first(x: ((CI08ArgumentTakesWrapped[String iso] & CI08ArgumentNeedsName) | None))
  =>
    match x
    | let i: (CI08ArgumentTakesWrapped[String iso] & CI08ArgumentNeedsName) =>
      i.k_ci08[CI08Wrapped[String iso]](CI08Wrapped[String iso])
    end

  fun second(): String =>
    let i: (CI08ArgumentTakesWrapped[String iso^] & CI08ArgumentNeedsName) =
      CI08ArgumentBoth
    i.k_ci08[CI08Wrapped[String iso^]](CI08Wrapped[String iso^])

interface val CI08CapabilityTakesTag[X: #any*]
  fun k_ci08[T: Any tag](): String
  fun g_ci08(): (CI08Wrap[X] | None)

interface val CI08CapabilityNeedsName
  fun k_ci08[T: CI08Named tag](): String
  fun j_ci08(): U32

class val CI08CapabilityBoth[X: #any*]
  new val create() => None
  fun k_ci08[T: Any tag](): String => "ran"
  fun g_ci08(): (CI08Wrap[X] | None) => None
  fun j_ci08(): U32 => 1

primitive CI08Capability
  fun apply(): String =>
    first(CI08CapabilityBoth[String iso])
    second[String iso]()

  fun first(x: CI08CapabilityBoth[String iso]): U32 => x.j_ci08()

  fun second[A: Any iso](): String =>
    let i: (CI08CapabilityTakesTag[String iso^] & CI08CapabilityNeedsName) =
      CI08CapabilityBoth[String iso^]
    i.k_ci08[A!]()

class CI08Holder[A]
  new create() => None

interface val CI08ThisTakesHolder[X: #any*]
  fun k_ci08[T: CI08Holder[this->String ref] ref](t: T): String
  fun g_ci08(): (CI08Wrap[X] | None)

interface val CI08ThisNeedsName
  fun k_ci08[T: CI08Named ref](t: T): String
  fun l_ci08(): U32

class val CI08ThisBoth[X: #any*]
  new val create() => None
  fun k_ci08[T: (CI08Holder[this->String ref] ref | CI08Named ref)](t: T): String => "ran"
  fun g_ci08(): (CI08Wrap[X] | None) => None
  fun l_ci08(): U32 => 1

primitive CI08This
  fun apply(): String =>
    first(CI08ThisBoth[String iso])
    second()

  fun first(x: CI08ThisBoth[String iso]): U32 => x.l_ci08()

  fun second(): String =>
    let i: (CI08ThisTakesHolder[String iso^] & CI08ThisNeedsName) =
      CI08ThisBoth[String iso^]
    i.k_ci08[CI08Holder[String val] ref](CI08Holder[String val])

primitive CI08P1
primitive CI08P2
primitive CI08P3
primitive CI08R1
primitive CI08R2

interface CI08J1
  fun f_ci08(): CI08J1

interface CI08I1[X, Y]
  fun f_ci08(): CI08I1[Y, X]

class CI08Q[A, B, C]
  new create() => None
  fun f_ci08(): CI08Q[B, C, A] => CI08Q[B, C, A]

interface val CI08RecursiveTakesJ1
  fun k_ci08[T: CI08J1 ref](t: T): String

interface val CI08RecursiveNeedsName
  fun k_ci08[T: CI08Named ref](t: T): String
  fun m_ci08(): U32

class val CI08RecursiveBoth
  new val create() => None
  fun k_ci08[T: (CI08I1[CI08R1, CI08R2] ref | CI08Named ref)](t: T): String => "ran"
  fun m_ci08(): U32 => 1

primitive CI08Recursive
  fun apply(): String =>
    let i: (CI08RecursiveTakesJ1 & CI08RecursiveNeedsName) = CI08RecursiveBoth
    i.k_ci08[CI08Q[CI08P1, CI08P2, CI08P3]](CI08Q[CI08P1, CI08P2, CI08P3])

primitive CI08Run
  fun apply(out: _SyncOut) =>
    out.push("call-intersection-generic-that-constraint-checks-miss", "constraint: " + CI08Constraint())
    out.push("call-intersection-generic-that-constraint-checks-miss", "argument: " + CI08Argument())
    out.push("call-intersection-generic-that-constraint-checks-miss", "capability: " + CI08Capability())
    out.push("call-intersection-generic-that-constraint-checks-miss", "this: " + CI08This())
    out.push("call-intersection-generic-that-constraint-checks-miss", "recursive: " + CI08Recursive())

interface val CI09L
  fun u8(): U8
interface val CI09K
  fun u16(): U16
interface CI09Y[Z: Any val]
  fun f_ci09[T: Any val](t: T): (Z | Stringable val) ?
interface CI09M2
  fun f_ci09[T: Any val](t: T): (Stringable val & CI09L)
interface CI09M1
  fun f_ci09[T: Any val](t: T): Stringable val ?
class CI09C
  fun f_ci09[T: Any val](t: T): U32 => 42
class CI09D
  fun f_ci09[T: Any val](t: T): U32 => 43
primitive CI09G[Z: Any val]
  fun call(x: (CI09M1 & CI09Y[Z] & CI09M2)): String =>
    x.f_ci09[U8](1).string()
primitive CI09Run
  fun apply(out: _SyncOut) =>
    out.push("call-intersection-narrower-type-argument", CI09G[(Stringable val & CI09K)].call(CI09C))
    out.push("call-intersection-narrower-type-argument", CI09G[(Stringable val & CI09K)].call(CI09D))

class val CI10Wrap[X: #any*]

interface val CI10TupleA
  fun o_ci10(x: (U8, U8)): U32

interface val CI10TupleB[X: #any*]
  fun o_ci10(x: ((U8, U8) | (U8, U16))): U32
  fun g_ci10(): (CI10Wrap[X] | None)

class val CI10TupleC[X: #any*]
  fun o_ci10(x: (U8, (U8 | U16))): U32 => x._1.u32() + 6
  fun g_ci10(): (CI10Wrap[X] | None) => None

primitive CI10Tuples
  fun apply(): U32 =>
    first(None)
    second()

  fun first(x: ((CI10TupleB[String iso] & CI10TupleA) | None)) => None

  fun second(): U32 =>
    let i: (CI10TupleB[String iso^] & CI10TupleA) = CI10TupleC[String iso^]
    i.o_ci10((U8(1), U8(2)))

interface val CI10ArgumentA[X: #any*]
  fun f_ci10(): I32
  fun k_ci10(x: U8, y: (U8 | None), z: U8): U8
  fun g_ci10(): (CI10Wrap[X] | None)

interface val CI10ArgumentB
  fun h_ci10(): I32
  fun k_ci10(x: (U8 | None), y: U8, z: U8): U8

class val CI10ArgumentC[X: #any*]
  fun f_ci10(): I32 => 7
  fun g_ci10(): (CI10Wrap[X] | None) => None
  fun h_ci10(): I32 => 8

  fun k_ci10(x: (U8 | None), y: (U8 | None), z: (U8 | None)): U8 =>
    match (x, y, z)
    | (let x': U8, let y': U8, let z': U8) => (((x' * 10) + y') * 10) + z'
    else
      0
    end

primitive CI10Arguments
  fun apply(): String =>
    first()
    second()
    third()

  fun first() =>
    let i: CI10ArgumentA[String iso^] = CI10ArgumentC[String iso^]

  fun second() =>
    let i: (CI10ArgumentA[String iso] & CI10ArgumentB) = CI10ArgumentC[String iso]

  fun third(): String =>
    let i: (CI10ArgumentA[String iso^] & CI10ArgumentB) = CI10ArgumentC[String iso^]
    i.f_ci10().string() + " " + i.k_ci10(1, 2, 3).string()

primitive CI10P1
primitive CI10P2
primitive CI10P3
primitive CI10R1
primitive CI10R2

interface CI10J1
  fun f_ci10(): CI10J1
  fun o_ci10(): U32

interface CI10J2
  fun g_ci10(): CI10J2

interface CI10I1[X, Y]
  fun f_ci10(): CI10I1[Y, X]
  fun o_ci10(): U32

interface CI10I2[X, Y]
  fun g_ci10(): CI10I2[Y, X]

class CI10Q[A, B, C]
  let _n: U32

  new create(n: U32) =>
    _n = n

  fun f_ci10(): CI10Q[B, C, A] => CI10Q[B, C, A](_n + 1)
  fun g_ci10(): CI10Q[B, C, A] => CI10Q[B, C, A](_n + 2)
  fun o_ci10(): U32 => _n

primitive CI10Recursive
  fun apply(): U32 =>
    let q = CI10Q[CI10P1, CI10P2, CI10P3](7)
    reach_j1(q)
    both[CI10Q[CI10P1, CI10P2, CI10P3]](q)

  fun reach_j1(j1: CI10J1) => None

  fun both[Z: (CI10J1 ref & CI10J2 ref)](z: Z): U32 =>
    let i: (CI10I1[CI10R1, CI10R2] & CI10I2[CI10R1, CI10R2]) = z
    i.o_ci10()

primitive CI10Run
  fun apply(out: _SyncOut) =>
    out.push("call-intersection-that-subtype-checks-miss", "tuples " + CI10Tuples().string())
    out.push("call-intersection-that-subtype-checks-miss", "arguments " + CI10Arguments())
    out.push("call-intersection-that-subtype-checks-miss", "recursive " + CI10Recursive().string())

primitive CI11P1
primitive CI11P2

class val CI11W[Z: Any val]
  new val create() => None

trait CI11M[X: Any val]
  fun val g[A: X](x: U8): String

trait CI11N[X: Any val]
  fun ref g[A: X](x: (U8 | None)): (String | None)

class CI11C is (CI11M[CI11W[(CI11P1 | CI11P2)]] & CI11N[CI11W[(CI11P1 | CI11P2)]])
  new create() => None
  fun box g[A: CI11W[(CI11P1 | CI11P2)]](x: (U8 | None)): String =>
    A.create()
    match x | None => "none" | let n: U8 => n.string() end

primitive CI11Run
  fun apply(out: _SyncOut) =>
    out.push("call-intersection-with-equal-union-type-argument", f[CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P2 | CI11P1)]](CI11C))
    out.push("call-intersection-with-equal-union-type-argument", g[CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P2 | CI11P1)]](CI11C))
    out.push("call-intersection-with-equal-union-type-argument", f[CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P1 | CI11P2)], CI11W[(CI11P1 | CI11P2)]](CI11C))

  fun f[X: Any val, Y: X, Z: X](m: (CI11M[X] ref & CI11N[X] ref)): String =>
    m.g[(Y | Z)](None).string()

  fun g[X: Any val, Y: X, Z: X](m: (CI11N[X] ref & CI11M[X] ref)): String =>
    m.g[(Y | Z)](None).string()

interface val CI12WidthFirst
  fun area_ci12(width: U32, height: U32): U32

interface val CI12HeightFirst
  fun area_ci12(height: U32, width: U32): U32

primitive CI12Shape is (CI12WidthFirst & CI12HeightFirst)
  fun area_ci12(x: U32, y: U32): U32 => (x * 10) + y

interface val CI12GetWidth
  fun shape_ci12(): CI12WidthFirst
  fun pair_ci12(): (U8, CI12WidthFirst)
  fun maybe_ci12(): ((U8, CI12WidthFirst) | None)
  fun apply_to_ci12(f: {(CI12WidthFirst): U32} val): U32
  fun keep_ci12[A: Any val](a: A): (A, CI12WidthFirst)

interface val CI12GetHeight
  fun shape_ci12(): CI12HeightFirst
  fun pair_ci12(): (U8, CI12HeightFirst)
  fun maybe_ci12(): ((U8, CI12HeightFirst) | None)
  fun apply_to_ci12(f: {(CI12HeightFirst): U32} val): U32
  fun keep_ci12[B: Any val](b: B): (B, CI12HeightFirst)

primitive CI12Get is (CI12GetWidth & CI12GetHeight)
  fun shape_ci12(): CI12Shape => CI12Shape
  fun pair_ci12(): (U8, CI12Shape) => (1, CI12Shape)
  fun maybe_ci12(): ((U8, CI12Shape) | None) => (2, CI12Shape)
  fun apply_to_ci12(f: {(CI12Shape): U32} val): U32 => f(CI12Shape)
  fun keep_ci12[C: Any val](c: C): (C, CI12Shape) => (c, CI12Shape)

class CI12Main
  let _out: _SyncOut

  new create(env: Env, out: _SyncOut) =>
    _out = out
    union(CI12Get)
    intersection(CI12Get)
    arrays([CI12Shape; CI12Shape])

    let w: (U8, CI12WidthFirst) = (6, CI12Shape)
    let h: (U8, CI12HeightFirst) = (7, CI12Shape)
    let either = if env.args.size() > 100 then w else h end
    _out.push("call-on-union-of-equivalent-types", either._1.string() + " " + either._2.area_ci12(6, 7).string())

  fun ref union(g: (CI12GetWidth | CI12GetHeight)) =>
    let shape = g.shape_ci12()
    let as_width: CI12WidthFirst = shape
    let as_height: CI12HeightFirst = shape
    _out.push("call-on-union-of-equivalent-types",
      shape.area_ci12(2, 3).string() + " " +
      as_width.area_ci12(where width = 2, height = 3).string() + " " +
      as_height.area_ci12(where width = 2, height = 3).string())

    (let n, let s) = g.pair_ci12()
    _out.push("call-on-union-of-equivalent-types", n.string() + " " + s.area_ci12(1, 2).string() + " " +
      g.pair_ci12()._1.string())

    match g.maybe_ci12()
    | (let m: U8, let x: CI12WidthFirst) =>
      _out.push("call-on-union-of-equivalent-types", m.string() + " " + x.area_ci12(3, 4).string())
    | None => _out.push("call-on-union-of-equivalent-types", "none")
    end

    _out.push("call-on-union-of-equivalent-types", g.apply_to_ci12({(x) => x.area_ci12(4, 5) }).string())
    _out.push("call-on-union-of-equivalent-types", g.keep_ci12[String]("keep")._1 + " " + g.keep_ci12(U8(8))._1.string())

    let shapes = [g.shape_ci12(); g.shape_ci12()]
    _out.push("call-on-union-of-equivalent-types", shapes.size().string())

  fun ref intersection(g: (CI12GetWidth & CI12GetHeight)) =>
    let get = g~shape_ci12()
    _out.push("call-on-union-of-equivalent-types", get().area_ci12(5, 6).string() + " " + g.pair_ci12()._1.string() + " " +
      g.apply_to_ci12({(x) => x.area_ci12(4, 5) }).string())

  fun ref arrays(a: (Array[CI12WidthFirst] | Array[CI12HeightFirst])) =>
    a.push(CI12Shape)

    for (i, shape) in a.pairs() do
      _out.push("call-on-union-of-equivalent-types", i.string() + " " + shape.area_ci12(i.u32(), 9).string())
    end

    for shape in a.values() do
      _out.push("call-on-union-of-equivalent-types", shape.area_ci12(7, 8).string())
    end

primitive CI12Run
  fun apply(env: Env, out: _SyncOut) =>
    CI12Main(env, out)

interface val CI13Wide
  fun u8(): U8

interface val CI13HasU16
  fun u16(): U16

interface CI13Fallible
  fun get_ci13(): Stringable val ?

trait CI13Guarded[A: Any val]
  fun get_ci13(): (Stringable val & CI13Wide)
  fun get_ci13(): U32 iftype A <: CI13HasU16 => 7

class CI13Both[A: Any val] is CI13Guarded[A]
  fun get_ci13(): (Stringable val & CI13Wide) => U64(9)
  fun get_ci13(): U32 iftype A <: CI13HasU16 => 7

class CI13Other
  fun get_ci13(): U16 => 5

primitive CI13Get[A: Any val]
  fun apply(x: ((CI13Fallible & CI13Guarded[A]) | CI13Other)): String =>
    x.get_ci13().string()

class CI13Item
  let name: String
  new create(name': String) => name = name'

interface CI13Viewed
  fun box item_ci13(x: this->CI13Item ref): this->CI13Item ref
  fun box one_ci13()

interface CI13Marked
  fun box two_ci13()

class CI13Reader
  fun box item_ci13(x: this->CI13Item ref): this->CI13Item ref => x
  fun box one_ci13() => None
  fun box two_ci13() => None

class CI13ValReader
  fun val item_ci13(x: CI13Item val): CI13Item val => x

primitive CI13GetItem
  fun apply(x: ((CI13Viewed val & CI13Marked val) | CI13ValReader val), y: CI13Item val)
    : String
  =>
    x.item_ci13(y).name

primitive CI13Run
  fun apply(out: _SyncOut) =>
    out.push("call-union-with-intersection-in-generic", CI13Get[U8](CI13Other))
    out.push("call-union-with-intersection-in-generic", CI13Get[U8](CI13Both[U8]))
    out.push("call-union-with-intersection-in-generic", CI13Get[String](CI13Other))
    out.push("call-union-with-intersection-in-generic", CI13Get[String](CI13Both[String]))

    let item = recover val CI13Item("item") end
    out.push("call-union-with-intersection-in-generic", CI13GetItem(recover val CI13Reader end, item))
    out.push("call-union-with-intersection-in-generic", CI13GetItem(recover val CI13ValReader end, item))

interface val CI14W
  fun area_ci14(width: U32, height: U32): U32

interface val CI14H
  fun area_ci14(height: U32, width: U32): U32

interface val CI14X
  fun f_ci14(): Array[CI14W] val
  fun x_ci14()

interface val CI14Y
  fun f_ci14(): Array[CI14H] val
  fun y_ci14()

interface val CI14Z
  fun f_ci14(): (Array[CI14W] val | Array[CI14H] val | None)
  fun z_ci14()

primitive CI14Square is (CI14W & CI14H)
  fun area_ci14(a: U32, b: U32): U32 => a * b

class val CI14Both
  new val create() => None
  fun f_ci14(): Array[CI14W] val => [CI14Square; CI14Square]
  fun x_ci14() => None
  fun y_ci14() => None

class val CI14Other
  let _none: Bool
  new val create(none: Bool) => _none = none
  fun f_ci14(): (Array[CI14H] val | None) =>
    if _none then None else [CI14Square; CI14Square; CI14Square] end
  fun z_ci14() => None

primitive CI14Run
  fun apply(out: _SyncOut) =>
    for v in [as ((CI14X & CI14Y) | CI14Z): CI14Both; CI14Other(true); CI14Other(false)].values() do
      out.push("call-with-result-that-another-member-covers", match v.f_ci14()
        | None => "none"
        | let a: Array[CI14W] val => "array of " + a.size().string()
        end)
    end

class CI15Log
  var entries: I32 = 0

interface CI15Keeps
  fun ref add_ci15(log: CI15Log ref)
  fun box value_ci15(): I32

interface CI15Tags
  fun tag add_ci15(log: CI15Log ref)
  fun tag id_ci15(): I32

class CI15Both
  fun tag add_ci15(log: CI15Log ref) => log.entries = log.entries + 1
  fun box value_ci15(): I32 => 3
  fun tag id_ci15(): I32 => 4

class CI15Holds
  var held: (CI15Log ref | None) = None
  fun ref add_ci15(log: CI15Log ref) =>
    log.entries = log.entries + 1
    held = log
  fun box value_ci15(): I32 =>
    match held
    | let log: CI15Log box => log.entries
    else
      0
    end

primitive CI15Chains
  fun intersection(x: (CI15Keeps iso & CI15Tags iso), log: CI15Log): I32 =>
    let y: (CI15Keeps ref & CI15Tags ref) = (consume x).>add_ci15(log)
    (y.value_ci15() * 5) + y.id_ci15()

  fun swapped(x: (CI15Tags iso & CI15Keeps iso), log: CI15Log): I32 =>
    let y: (CI15Tags ref & CI15Keeps ref) = (consume x).>add_ci15(log)
    (y.value_ci15() * 5) + y.id_ci15()

  fun union(x: (CI15Holds iso | CI15Both iso), log: CI15Log): I32 =>
    match \exhaustive\ (consume x).>add_ci15(log)
    | let h: CI15Holds ref => h.value_ci15()
    | let b: CI15Both iso => (b.value_ci15() * 5) + b.id_ci15()
    end

primitive CI15Run
  fun apply(out: _SyncOut) =>
    let log: CI15Log ref = CI15Log
    var sum = CI15Chains.intersection(recover CI15Both end, log)
    sum = sum + CI15Chains.swapped(recover CI15Both end, log)
    sum = sum + CI15Chains.union(recover CI15Holds end, log)
    sum = sum + CI15Chains.union(recover CI15Both end, log)
    out.exit("chain-member-methods-codegen", sum + (log.entries * 10))

class CI16Value
  let n: I32 = 8
  fun trn trn_method() => None
  fun iso iso_method() => None
  fun box get(): I32 => n
  fun tag get_tag(): I32 => 8

class CI16Cell[A]
  var item: A
  new create(a: A) => item = consume a

primitive CI16Chains[A: CI16Value trn, I: CI16Value iso]
  fun on_trn(x: A): I32 => (consume x).>trn_method().get()
  fun on_iso(x: I): I32 => (consume x).>trn_method().get()
  fun iso_method(x: I): I32 => (consume x).>iso_method().get_tag()
  fun on_viewpoint(x: iso->A): I32 => (consume x).>trn_method().get()
  fun on_field(c: CI16Cell[A] trn): I32 => (consume c).item.>trn_method().get()

  fun captured(x: A): I32 =>
    {()(y = (consume x).>trn_method()): I32 => y.get() }()

  fun out_of_iftype[B: CI16Value #any](x: A): I32 =>
    let y = iftype A <: B then (consume x).>trn_method() else None end
    match y
    | let v: CI16Value box => v.get()
    else
      0
    end

primitive CI16Run
  fun apply(out: _SyncOut) =>
    let c = CI16Chains[CI16Value trn, CI16Value iso]
    let sum =
      c.on_trn(recover CI16Value end) +
      c.on_iso(recover CI16Value end) +
      c.iso_method(recover CI16Value end) +
      c.on_viewpoint(recover CI16Value end) +
      c.on_field(recover CI16Cell[CI16Value trn](recover CI16Value end) end) +
      c.captured(recover CI16Value end) +
      c.out_of_iftype[CI16Value trn](recover CI16Value end)
    out.exit("chain-weakened-type-param-codegen", sum)

class CI17X

type CI17A0 is (CI17X iso, None)
type CI17E0 is (CI17X iso^, None)
type CI17A1 is (CI17A0, None)
type CI17E1 is (CI17E0, None)
type CI17A2 is (CI17A1, None)
type CI17E2 is (CI17E1, None)

trait CI17T[A: #any*]
  fun name(): String

class CI17V is CI17T[CI17E2]
  fun name(): String => "V"

class CI17R is CI17T[CI17A2]
  fun name(): String => "R"

trait CI17Get
  fun ref get(): String

class CI17Hold[A: #any*] is CI17Get
  let t: CI17T[A] ref
  new create(t': CI17T[A] ref) => t = t'
  fun ref get(): String => t.name()

primitive CI17Run
  fun apply(out: _SyncOut) =>
    let holds: Array[CI17Get] = holds.create()
    holds.push(CI17Hold[CI17E2](CI17V))
    holds.push(CI17Hold[CI17A2](CI17R))
    for hold in holds.values() do
      out.push("codegen-call-through-generic-code-with-ephemeral-in-nested-aliases", hold.get())
    end

class CI18X
class CI18Many[A: #any*]

type CI18Rec[A: #any*] is (A | CI18Many[CI18Rec[A]])
type CI18P is CI18Rec[CI18X iso]
type CI18E is CI18Rec[CI18X iso^]

trait CI18T[A: #any*]
  fun name(): String

class CI18V is CI18T[CI18E]
  fun name(): String => "V"

class CI18R is CI18T[CI18P]
  fun name(): String => "R"

trait CI18Get
  fun ref get(): String

class CI18Hold[A: #any*] is CI18Get
  let t: CI18T[A] ref
  new create(t': CI18T[A] ref) => t = t'
  fun ref get(): String => t.name()

primitive CI18Run
  fun apply(out: _SyncOut) =>
    let holds: Array[CI18Get] = holds.create()
    holds.push(CI18Hold[CI18E](CI18V))
    holds.push(CI18Hold[CI18P](CI18R))
    for hold in holds.values() do
      out.push("codegen-call-through-generic-code-with-ephemeral-in-recursive-alias", hold.get())
    end

class CI19X

type CI19P is (CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso)
type CI19E is (CI19X iso^, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso, CI19X iso)

trait CI19T[A: #any*]
  fun name(): String

class CI19V is CI19T[CI19E]
  fun name(): String => "V"

class CI19R is CI19T[CI19P]
  fun name(): String => "R"

trait CI19Get
  fun ref get(): String

class CI19Hold[A: #any*] is CI19Get
  let t: CI19T[A] ref
  new create(t': CI19T[A] ref) => t = t'
  fun ref get(): String => t.name()

primitive CI19Run
  fun apply(out: _SyncOut) =>
    let holds: Array[CI19Get] = holds.create()
    holds.push(CI19Hold[CI19E](CI19V))
    holds.push(CI19Hold[CI19P](CI19R))
    for hold in holds.values() do
      out.push("codegen-call-through-generic-code-with-many-iso-types", hold.get())
    end

class CI20X

trait CI20T[A: #any*, B]
  fun name(): String

class CI20V is CI20T[CI20X iso^, CI20X iso]
  fun name(): String => "V"

class CI20R is CI20T[CI20X iso, CI20X iso]
  fun name(): String => "R"

trait CI20Get
  fun ref get(): String

class CI20Hold[A: #any*] is CI20Get
  let t: CI20T[A, CI20X iso] ref
  new create(t': CI20T[A, CI20X iso] ref) => t = t'
  fun ref get(): String => t.name()

primitive CI20Run
  fun apply(out: _SyncOut) =>
    let holds: Array[CI20Get] = holds.create()
    holds.push(CI20Hold[CI20X iso^](CI20V))
    holds.push(CI20Hold[CI20X iso](CI20R))

    for hold in holds.values() do
      out.push("codegen-call-through-generic-code-with-one-of-two-ephemerals", hold.get())
    end

class val CI21Wrap[X: #any*]

interface val CI21A
  fun o_ci21(x: (U8, U8, U8)): U32

interface val CI21B2
  fun o_ci21(x: ((U8, U8, U8) | (U16, U8, U8) | (U8, U8))): U32

interface val CI21B3[X: #any*]
  fun o_ci21(x: ((U8, U8, U8) | (U8, U8, U16))): U32
  fun g_ci21(): (CI21Wrap[X] | None)

class val CI21Q[X: #any*]
  fun o_ci21(x: (U8, U8, (U8 | U16))): U32 =>
    (x._1.u32() * 100) + (x._2.u32() * 10) + match x._3
    | let n: U8 => n.u32()
    | let n: U16 => n.u32()
    end
  fun g_ci21(): (CI21Wrap[X] | None) => None

primitive CI21Run
  fun apply(out: _SyncOut) =>
    one(None)
    two(None)

    if three() == 123 then
      out.exit("forwarding-method-shared-by-two-signatures", 1)
    end

  fun one(x: ((CI21B2 & CI21A) | None)) =>
    match x
    | let y: (CI21B2 & CI21A) => y.o_ci21((U8(1), U8(2), U8(3)))
    end

  fun two(x: ((CI21B3[String iso] & CI21A) | None)) => None

  fun three(): U32 =>
    let i: (CI21B3[String iso^] & CI21A) = CI21Q[String iso^]
    i.o_ci21((U8(1), U8(2), U8(3)))

trait val CI22T
  fun f(x: ((U8, U8) | (U8, U16))): U32

class val CI22C is CI22T
  fun f(x: (U8, (U8 | U16))): U32 =>
    x._1.u32() + match x._2
    | let n: U8 => n.u32()
    | let n: U16 => n.u32()
    end

primitive CI22Run
  fun apply(out: _SyncOut) =>
    let t: CI22T = CI22C
    if (t.f((U8(1), U8(2))) == 3) and (t.f((U8(1), U16(300))) == 301) then
      out.exit("forwarding-union-of-tuples-to-a-tuple-parameter", 1)
    end

trait CI23HasApply
  new val create()
  fun apply[X: Any val](x: X): X => x

trait CI23HasApplyAndArgument
  new val create(n: U8 = 50)
  fun apply[X: Any val](x: X): X

class val CI23Same is CI23HasApply
  new val create() => None

class val CI23AddsOne is CI23HasApply
  new val create() => None
  fun apply[X: Any val](x: X): X => iftype X <: U8 then x + 1 else x end

class val CI23AddsN is CI23HasApplyAndArgument
  let _n: U8
  new val create(n: U8 = 5) => _n = n
  fun apply[X: Any val](x: X): X => iftype X <: U8 then x + _n else x end

class CI23Calls[A: CI23HasApply val, B: CI23HasApplyAndArgument val]
  let field: U8 = A[U8](1)

  fun number(): U8 => A[U8](2)
  fun string(): String => A[String]("text")
  fun named(): U8 => A[U8](where x = 3)
  fun default_argument(): U8 => B[U8](4)
  fun argument(): U8 => B(3)[U8](4)
  fun of_method[C: A](): U8 => C[U8](5)
  fun in_lambda(): U8 => {(): U8 => A[U8](6)}()
  fun in_default(x: U8 = A[U8](7)): U8 => x

primitive CI23Run
  fun apply(out: _SyncOut) =>
    let same = CI23Calls[CI23Same, CI23AddsN]
    out.push("generic-apply-on-type-parameter", "same " + same.number().string())
    out.push("generic-apply-on-type-parameter", "same " + same.string())

    let adds = CI23Calls[CI23AddsOne, CI23AddsN]
    out.push("generic-apply-on-type-parameter", "field " + adds.field.string())
    out.push("generic-apply-on-type-parameter", "number " + adds.number().string())
    out.push("generic-apply-on-type-parameter", "string " + adds.string())
    out.push("generic-apply-on-type-parameter", "named " + adds.named().string())
    out.push("generic-apply-on-type-parameter", "default argument " + adds.default_argument().string())
    out.push("generic-apply-on-type-parameter", "argument " + adds.argument().string())
    out.push("generic-apply-on-type-parameter", "of method " + adds.of_method[CI23AddsOne]().string())
    out.push("generic-apply-on-type-parameter", "in lambda " + adds.in_lambda().string())
    out.push("generic-apply-on-type-parameter", "in default " + adds.in_default().string())

interface CI24HasGet
  fun get_ci24(): (U64 | None)

class CI24Hi
  new create() => None
  fun get_ci24(): U64 => 7

class CI24G[A: CI24HasGet box]
  fun f(x: A): String =>
    let v: (U64 | None) = x.get_ci24()
    v.string()

  fun g(x: A): String =>
    match x.get_ci24()
    | let n: U64 => "u64 " + n.string()
    | None => "none"
    end

primitive CI24Run
  fun apply(out: _SyncOut) =>
    out.push("generic-call-result-narrowed-by-type-argument", CI24G[CI24Hi box].f(CI24Hi))
    out.push("generic-call-result-narrowed-by-type-argument", CI24G[CI24Hi box].g(CI24Hi))

trait CI25Source[A: Any val]
  fun value(): A
  fun or_else[B: Any val](b: B): CI25Source[(A | B)]

class CI25Just[A: Any val] is CI25Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): CI25Just[(A | B)] =>
    CI25Just[(A | B)](_a)

class CI25Provides[A: Any val] is CI25Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): CI25Provides[(B | A)] =>
    CI25Provides[(B | A)](_a)

class CI25Converts[A: Any val] is CI25Source[A]
  let _a: A

  new create(a: A) =>
    _a = a

  fun value(): A => _a

  fun or_else[B: Any val](b: B): CI25Source[(A | B)] =>
    CI25Just[(A | B)](_a)

primitive CI25Run
  fun apply(out: _SyncOut) =>
    show(out, "just", CI25Just[U8](1))
    show(out, "provides", CI25Provides[U8](2))
    show(out, "converts", CI25Converts[U8](3))

  fun show(out: _SyncOut, name: String, source: CI25Source[U8]) =>
    match \exhaustive\ source.or_else[String]("x").value()
    | let n: U8 => out.push("generic-method-returning-a-union-of-type-parameters", name + " " + n.string())
    | let s: String => out.push("generic-method-returning-a-union-of-type-parameters", name + " " + s)
    end

type CI26N is None

class CI26G[A: Any val]
  fun pick(x: (A | CI26N | I8)): (A | CI26N | I8) =>
    match x
    | let r: (A | CI26N | I8) => return r
    end

primitive CI26Run
  fun apply(out: _SyncOut) =>
    match CI26G[(U8 | None)].pick(U8(3))
    | let u: U8 => out.push("generic-union-argument-repeats-written-alias", u.string())
    | None => out.push("generic-union-argument-repeats-written-alias", "none")
    end

interface val CI27Sizes
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U32
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U64
  fun size_ci27[X: Any val](x: X): (U8 | None)
  fun name_ci27(): String

interface val CI27IntSizes
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U32 or X <: U64
  fun size_ci27[X: Any val](x: X): (U8 | None)
  fun name_ci27(): String

trait val CI27Small
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U32
  fun size_ci27[X: Any val](x: X): (U8 | None)
  fun name_ci27(): String

trait val CI27Large
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U64
  fun size_ci27[X: Any val](x: X): (U8 | None)

primitive CI27Both is (CI27Small & CI27Large)
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U32 => 4
  fun size_ci27[X: Any val](x: X): U8 iftype X <: U64 => 8
  fun size_ci27[X: Any val](x: X): (U8 | None) => None
  fun name_ci27(): String => "both"

primitive CI27Run
  fun apply(out: _SyncOut) =>
    show(out, small_first(CI27Both))
    show(out, large_first(CI27Both))
    show(out, bounded[(CI27Small & CI27Large)](CI27Both))
    show(out, one_guard(CI27Both))

  fun small_first(b: (CI27Small & CI27Large)): CI27Sizes => b

  fun large_first(b: (CI27Large & CI27Small)): CI27Sizes => b

  fun one_guard(b: (CI27Small & CI27Large)): CI27IntSizes => b

  fun bounded[T: (CI27Large & CI27Small)](t: T): CI27Sizes => t

  fun show(out: _SyncOut, s: (CI27Sizes | CI27IntSizes)) =>
    out.push("interface-specializations-from-intersection-members",
      s.name_ci27() + " " + text(s.size_ci27[U32](0)) + " " + text(s.size_ci27[U64](0)) +
      " " + text(s.size_ci27[String]("")))

  fun text(size: (U8 | None)): String =>
    match size
    | let u: U8 => u.string()
    | None => "none"
    end

interface CI28I
  fun f_ci28(): U8
  fun o_ci28(): U8

interface CI28HasF
  fun f_ci28(): U8

trait CI28A
  fun f_ci28(): U8 => 3

trait CI28A2
  fun f_ci28(): U8 => 5

trait CI28B
  fun o_ci28(): U8 => 7

type CI28BB is CI28B

class CI28C is (CI28A & CI28B)
  fun both(x: (this->CI28A & this->CI28B)): U8 => CI28Via.via_box(x)

class CI28C2 is (CI28A2 & CI28B)

primitive CI28Via
  fun via(i: CI28I): U8 => (i.f_ci28() * 10) + i.o_ci28()
  fun via_box(i: CI28I box): U8 => (i.f_ci28() * 10) + i.o_ci28()
  fun param[T: (CI28HasF ref & CI28B ref)](x: T): U8 => via(x)

primitive CI28Run
  fun apply(out: _SyncOut) =>
    let alias_member: (CI28A & CI28BB) = CI28C
    let isect_union: ((CI28A & CI28BB) | (CI28A2 & CI28BB)) = CI28C2
    let c: CI28C ref = CI28C

    if (CI28Via.via(alias_member) == 37) and (CI28Via.via(isect_union) == 57) and
      (CI28Via.param[CI28C](CI28C) == 37) and (c.both(c) == 37)
    then
      out.exit("isect-sub-interface-non-nominal-members", 1)
    end

interface CI29I1
  fun f_ci29(x: U8): String

interface CI29I2
  fun f_ci29(): String

class CI29D
  new create() => None
  fun f_ci29(x: U8 = 1): String => x.string()

class CI29C
  new create() => None
  fun f_ci29(): String => "c"

primitive CI29Run
  fun apply(out: _SyncOut) =>
    let u: ((CI29I1 & CI29I2) | CI29C) = CI29D
    out.push("missing-parameter-of-intersection-in-union", u.f_ci29())
    let v: (CI29C | (CI29I2 & CI29I1)) = CI29C
    out.push("missing-parameter-of-intersection-in-union", v.f_ci29())

trait val CI30A
  fun f(x: U8): U8
  fun bool(x: Bool): String
  fun float(x: F64): String
  fun element(x: (U8, U8)): U8

trait val CI30B
  fun f(x: (U8 | None)): U8
  fun bool(x: (Bool | None)): String
  fun float(x: (F64 | None)): String
  fun element(x: ((U8 | None), U8)): U8

trait val CI30D
  fun f(x: (U8 ref | U8 val)): U8
  fun bool(x: (Bool ref | Bool val)): String
  fun float(x: (F64 ref | F64 val)): String
  fun element(x: ((U8 ref | U8 val), U8)): U8

class val CI30Both is (CI30A & CI30B)
  fun f(x: (U8 | None)): U8 => 1
  fun bool(x: (Bool | None)): String => ""
  fun float(x: (F64 | None)): String => ""
  fun element(x: ((U8 | None), U8)): U8 => 1

class val CI30C is (CI30A & CI30D)
  fun f(x: U8 box): U8 => x + 1
  fun bool(x: Bool box): String => x.string()
  fun float(x: F64 box): String => x.string()
  fun element(x: (U8 box, U8)): U8 => x._1 + x._2
  fun val hop(out: _SyncOut) => CI30Use(this, out)

primitive CI30Use
  fun apply(d: CI30D, out: _SyncOut) =>
    out.push("number-union-parameters-of-two-traits", d.f(U8(4)).string())
    out.push("number-union-parameters-of-two-traits", d.bool(true))
    out.push("number-union-parameters-of-two-traits", d.float(F64(1.5)))
    out.push("number-union-parameters-of-two-traits", d.element((U8(4), 3)).string())

// Do not reorder: call go before later in apply so ponyc reaches
// CI30B's methods before CI30D's.
primitive CI30Run
  fun apply(out: _SyncOut) =>
    go(CI30Both)
    later(out)

  fun go(x: (CI30B & CI30A)) =>
    x.f(None)
    x.bool(None)
    x.float(None)
    x.element((None, 1))

  fun later(out: _SyncOut) => CI30C.hop(out)

class val CI31A
class \nosupertype\ val CI31B

trait CI31T1
  fun f(): (((CI31A | CI31B), U8) | U16)
trait CI31T2
  fun f(): Any val

class CI31C is (CI31T1 & CI31T2)
  fun f(): ((CI31A, U8) | U16) => (CI31A, 3)

// A tuple with a CI31A is an Any val, and a tuple with a CI31B isn't. So the
// call can return a tuple, although its type in CI31T1 isn't a subtype of
// Any val.
primitive CI31Run
  fun apply(out: _SyncOut) =>
    let c: (CI31T1 & CI31T2) = CI31C
    out.push("tuple-with-nosupertype-in-a-union-and-any",
      match c.f()
      | (let a: CI31A, let n: U8) => "tuple " + n.string()
      | let n: U16 => "number " + n.string()
      end)

class CI32C
  let n: U32
  new create(n': U32) => n = n'

interface CI32M0
  fun f(p: (U16 | CI32C ref)): String
  fun m0()
interface CI32M1
  fun f(p: (U16 | CI32C val)): String
  fun m1()
interface CI32M2
  fun f(p: U8): String
  fun m2()

class CI32A
  fun f(p: (U8 | U16 | CI32C box)): String =>
    match p
    | let u: U8 => "U8 " + u.string()
    | let u: U16 => "U16 " + u.string()
    | let c: CI32C box => "class " + c.n.string()
    end
  fun m0() => None
  fun m1() => None
  fun m2() => None

// Both members of the union have CI32M2's method, which takes a U8. Their other
// methods take a U16 or a CI32C instead, and CI32A's method must get that
// argument unchanged.
primitive CI32Run
  fun apply(out: _SyncOut) =>
    let x: ((CI32M0 box & CI32M2 box) | (CI32M1 box & CI32M2 box)) = CI32A
    out.push("union-of-intersections-with-a-common-member", x.f(U16(300)))
    out.push("union-of-intersections-with-a-common-member",
      x.f(recover CI32C(42) end))
    out.push("union-of-intersections-with-a-common-member", x.f(U8(7)))

interface CI33M0
  fun number(p: (U16 | U32)): String
  fun result(p: (U16 | U32)): U16
  fun tuple(): (U8, U8)
  fun fails(p: (U16 | U32)): U16
  fun default(p: U16, q: U8 = 2): String
  fun m0()
interface CI33M1
  fun number(p: (U16 | U64)): String
  fun result(p: (U16 | U64)): U16
  fun tuple(): (U8, U8)
  fun fails(p: (U16 | U64)): U16
  fun default(p: U16, q: U16 = 3): String
  fun m1()
interface CI33M2
  fun number(p: U8): String
  fun result(p: U8): (U16 | None)
  fun tuple(): ((U8, U8) | None)
  fun fails(p: U8): U16 ?
  fun default(p: U16): String
  fun m2()

type CI33Both is ((CI33M0 box & CI33M2 box) | (CI33M1 box & CI33M2 box))

class CI33A
  fun number(p: (U8 | U16 | U32 | U64)): String =>
    match p
    | let u: U8 => "U8 " + u.string()
    | let u: U16 => "U16 " + u.string()
    else "other"
    end
  fun result(p: (U8 | U16 | U32 | U64)): U16 => 301
  fun tuple(): (U8, U8) => (1, 7)
  fun fails(p: (U8 | U16 | U32 | U64)): U16 => 302
  fun default(p: U16, q: (U8 | U16) = U8(1)): String =>
    p.string() + " " + match q | let u: U8 => "U8 " + u.string()
    | let u: U16 => "U16 " + u.string() end
  fun m0() => None
  fun m1() => None
  fun m2() => None

// The common member has a narrower parameter, a wider result, a `?` or fewer
// parameters.
primitive CI33Run
  fun apply(out: _SyncOut) =>
    let x: CI33Both = CI33A
    let k = "common-member-with-another-signature"
    out.push(k, x.number(U16(300)))
    out.push(k, through_typeparam[CI33Both](x))
    out.push(k, x.result(U16(300)).string())
    (let a, let b) = x.tuple()
    out.push(k, a.string() + " " + b.string())
    out.push(k, x.fails(U16(300)).string())
    out.push(k, x.default(5))

  fun through_typeparam[T: CI33Both](x: T): String =>
    x.number(U16(300))

interface val CI34M0
  fun f(): U8
  fun m0()
interface val CI34M1
  fun f(): U16
  fun m1()
interface val CI34M2
  fun f(): String
  fun m2()
interface val CI34M3
  fun f(): Bool
  fun m3()
interface val CI34Any
  fun f(): Any val

primitive CI34D
  fun f(): U16 => 77

// No object has the methods of an intersection in these unions, because no
// value is a U8 and a String. So the type of such a method doesn't matter for a
// call on a CI34D.
primitive CI34Run
  fun apply(out: _SyncOut) =>
    go[((CI34M0 & CI34M2) | (CI34M1 & CI34M2) | CI34D)](CI34D, out)
    go[(((CI34M0 & CI34M2) | (CI34M1 & CI34M3)) | CI34D)](CI34D, out)
    go[(CI34Nested | CI34D)](CI34D, out)

  fun go[T: CI34Any](x: T, out: _SyncOut) =>
    out.push("union-with-members-that-no-object-has",
      match x.f() | let u: U16 => "U16 " + u.string() else "other" end)

type CI34Nested is ((CI34M0 & CI34M2) | (CI34M1 & CI34M2))

// An argument can fit what CI32M0 and CI32M1 both take, or what CI32M2 takes.
primitive CI36Run
  fun apply(out: _SyncOut) =>
    go[((CI32M0 box & CI32M2 box) | (CI32M1 box & CI32M2 box))](CI32A, out)
    go[CI32A box](CI32A, out)

  fun go[T: ((CI32M0 box | CI32M1 box) & CI32M2 box)](x: T, out: _SyncOut) =>
    out.push("argument-for-one-group-of-methods", x.f(U16(300)))
    out.push("argument-for-one-group-of-methods", x.f(recover CI32C(42) end))
    out.push("argument-for-one-group-of-methods", x.f(U8(7)))
    let n: (U8 | U16) = if out.any() then U16(301) else U8(8) end
    out.push("argument-for-one-group-of-methods", x.f(n))
    let g = x~f(U16(302))
    out.push("argument-for-one-group-of-methods", g())

interface CI37I0
  fun i0(): String
interface CI37I1
  fun i1(): String

class CI37C
  new create() => None
  fun i0(): String => "i0"
  fun i1(): String => "i1"

class val CI37D[X: Stringable val]
  new val create() => None
  fun i0(): String => "d0"
  fun i1(): String => "d1"
class val CI37E
  new val create() => None
  fun i0(): String => "e0"
  fun i1(): String => "e1"

class CI37A
  new create() => None
  fun k(x: CI37I0 val, n: U8): String => "A " + x.i0() + " " + n.string()
  fun f(x: CI37I0 ref, n: U8 = 1): String => "A " + x.i0() + " " + n.string()
  fun g(x: (CI37I0 ref, U8)): String => "A " + x._1.i0() + " " + x._2.string()
  fun h[T: Stringable val](x: (CI37I0 ref, T)): String =>
    "A " + x._1.i0() + " " + x._2.string()
class CI37B
  new create() => None
  fun k(x: CI37I1 box, n: U8): String => "B " + x.i1() + " " + n.string()
  fun f(x: CI37I1 box, n: U8 = 2): String => "B " + x.i1() + " " + n.string()
  fun g(x: (CI37I1 box, U8)): String => "B " + x._1.i1() + " " + x._2.string()
  fun h[U: Stringable val](x: (CI37I1 box, U)): String =>
    "B " + x._1.i1() + " " + x._2.string()

// The lambda takes the intersection of the types that the methods take.
primitive CI37Run
  fun apply(out: _SyncOut) =>
    go(CI37A, out)
    go(CI37B, out)

  fun go(x: (CI37A | CI37B), out: _SyncOut) =>
    let f = x~f()
    out.push("partial-application-of-a-union", f(CI37C))
    out.push("partial-application-of-a-union", f(CI37C, 3))
    let f4 = x~f(where n = 4)
    out.push("partial-application-of-a-union", f4(CI37C))
    let g = x~g()
    out.push("partial-application-of-a-union", g((CI37C, 5)))
    let h = x~h[U16]()
    out.push("partial-application-of-a-union", h((CI37C, 600)))
    bound[String](x, out)
    bound[CI37E](x, out)

  // The lambda stores the argument as a (CI37I0 val & CI37I1 val).
  fun bound[X: Any val](x: (CI37A | CI37B), out: _SyncOut) =>
    let k = x~k(iftype X <: Stringable val then CI37D[X] else CI37E end)
    out.push("partial-application-of-a-union", k(6))
    out.push("partial-application-of-a-union", k(7))

// Calls through a trait, an interface, or a union where a concrete type's
// method declares different parameter or result types from the called method.
trait val CI38Parser
  fun parse(a: U8): (U32, (String | None))

class val CI38Named is CI38Parser
  new val create() => None
  fun parse(a: U8): (U32, String) => (1 + a.u32(), "named")

class val CI38Unnamed is CI38Parser
  new val create() => None
  fun parse(a: U8): (U32, None) => (2 + a.u32(), None)

// Two traits whose methods return different tuple types with the same
// representation.
trait val CI38Texts
  fun read(a: U8): (U32, (String | None)) ?
  fun omitted(a: U8, b: U8 = 1): (U32, (String | None))

trait val CI38Flags
  fun read(a: U8): (U32, (String | Bool)) ?
  fun omitted(a: U8, b: U8 = 2): (U32, (String | Bool))

class val CI38Short is (CI38Texts & CI38Flags)
  new val create() => None
  fun read(a: U8): (U32, String) => (1 + a.u32(), "a")
  fun omitted(a: U8, b: U8 = 3): (U32, String) => ((a + b).u32(), "a")

class val CI38Long is (CI38Texts & CI38Flags)
  new val create() => None
  fun read(a: U8): (U32, String) => (2 + a.u32(), "bb")
  fun omitted(a: U8, b: U8 = 4): (U32, String) => ((a + b).u32(), "bb")

// Only one class has this trait.
trait val CI38Lone
  fun wide(a: U128): (U128, (String | None)) ?

class val CI38Only is CI38Lone
  new val create() => None
  fun wide(a: (U128 | None)): (U128, String) ? =>
    match a
    | 0 => error
    | let n: U128 => (n << 64, "only")
    | None => (7, "none")
    end

// Tuple parameter widened in concrete subtypes (distinct LLVM struct types).
trait val CI38PairTake
  fun take(p: (String, (String, String))): String

class val CI38PairA is CI38PairTake
  new val create() => None
  fun take(p: (String, (String, (String | None)))): String =>
    p._1 + ":" + p._2._1 + ":" +
      match p._2._2 | let s: String => s | None => "none" end

class val CI38PairB is CI38PairTake
  new val create() => None
  fun take(p: (String, (String, (String | Bool)))): String =>
    p._1 + "/" + p._2._1 + "/" +
      match p._2._2 | let s: String => s | let b: Bool => b.string() end

class val CI38Shown
  new val create() => None
  fun string(): String iso^ => "shown".clone()

// Each call makes garbage, so a collection can run between two calls.
trait val CI38Makes
  fun make(a: U32): (String, (String | None))

class val CI38MakesOne is CI38Makes
  new val create() => None
  fun make(a: U32): (String, None) => (a.string(), None)

class val CI38MakesTwo is CI38Makes
  new val create() => None
  fun make(a: U32): (String, String) => (a.string(), (a + 1).string())

primitive CI38Calls
  fun \noinline\ number[P: CI38Parser](p: P, a: U8): U32 => p.parse(a)._1

  fun \noinline\ name(p: (CI38Named | CI38Unnamed), a: U8): String =>
    match p.parse(a)
    | (_, let s: String) => s
    | (_, None) => "none"
    end

  fun \noinline\ texts(t: CI38Texts, a: U8): String =>
    try
      (let n, let s) = t.read(a)?
      n.string() + " " + match s | let s': String => s' | None => "none" end
    else
      "error"
    end

  fun \noinline\ flags(t: CI38Flags, a: U8): String =>
    try
      (let n, let s) = t.read(a)?
      n.string() + " " +
        match s | let s': String => s' | let b: Bool => b.string() end
    else
      "error"
    end

  fun \noinline\ omitted(t: CI38Texts, f: CI38Flags, a: U8): String =>
    t.omitted(a)._1.string() + " " + f.omitted(a)._1.string()

  fun \noinline\ lone(t: CI38Lone, a: U128): String =>
    try
      (let n, let s) = t.wide(a)?
      n.string() + " " + match s | let s': String => s' | None => "none" end
    else
      "error"
    end

  fun \noinline\ pair_take(t: CI38PairTake,
    p: (String, (String, String))): String
  =>
    t.take(p)

  // The receiver can be a number, so this call goes through the vtable.
  fun \noinline\ shows(s: (CI38Shown | U8)): String => s.string()

  fun \noinline\ makes(m: (CI38MakesOne | CI38MakesTwo), count: U32): USize =>
    var size: USize = 0
    var i: U32 = 0

    while i < count do
      size = size +
        match m.make(i)
        | (let a: String, let b: String) => a.size() + b.size()
        | (let a: String, None) => a.size()
        end
      i = i + 1
    end

    size

primitive CI38Run
  fun apply(env: Env, out: _SyncOut) =>
    let a = env.args.size().u8()

    for p in [as (CI38Named | CI38Unnamed): CI38Named; CI38Unnamed].values() do
      out.push("call-converts-result-of-each-type", "parse " +
        CI38Calls.number[(CI38Named | CI38Unnamed)](p, a).string() +
        " " + CI38Calls.name(p, a))
    end

    for s in [as (CI38Short | CI38Long): CI38Short; CI38Long].values() do
      out.push("call-converts-result-of-each-type",
        "read " + CI38Calls.texts(s, a) + ", " + CI38Calls.flags(s, a))
      out.push("call-converts-result-of-each-type",
        "omitted " + CI38Calls.omitted(s, s, a))
    end

    out.push("call-converts-result-of-each-type",
      "lone " + CI38Calls.lone(CI38Only, a.u128()) + ", " +
      CI38Calls.lone(CI38Only, 0))
    for t in [as CI38PairTake: CI38PairA; CI38PairB].values() do
      out.push("call-converts-result-of-each-type",
        "pair " + CI38Calls.pair_take(t, ("x", ("y", "z"))))
    end
    out.push("call-converts-result-of-each-type",
      "shows " + CI38Calls.shows(CI38Shown) + " " + CI38Calls.shows(a))
    out.push("call-converts-result-of-each-type",
      "makes " + CI38Calls.makes(CI38MakesOne, 100_000).string() + " " +
      CI38Calls.makes(CI38MakesTwo, 100_000).string())

interface tag CI35M0
  be f(p: (U16 | String), out: OutStream)
  fun tag m0()
interface tag CI35M1
  be f(p: (U16 | Bool), out: OutStream)
  fun tag m1()
interface tag CI35M2
  be f(p: U8, out: OutStream)
  fun tag m2()

actor CI35A
  new create() => None
  be f(p: (U8 | U16 | String | Bool), out: OutStream) =>
    out.print("behavior-of-a-common-member: " + p.string())
  fun tag m0() => None
  fun tag m1() => None
  fun tag m2() => None

// Run this after the other lines are printed. Then its lines come last, because
// messages arrive in causal order.
primitive CI35Run
  fun apply(out: OutStream) =>
    let x: ((CI35M0 & CI35M2) | (CI35M1 & CI35M2)) = CI35A
    x.f(U16(300), out)
    x.f(U8(7), out)
