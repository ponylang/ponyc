type IG01Opt[X] is (X | None)
type IG01FrozenOpt[X] is IG01Opt[X] val

primitive IG01Run
  fun apply(out: _SyncOut) =>
    let a: IG01FrozenOpt[Array[U8]] = recover val [as U8: 1; 2] end
    match a
    | let arr: Array[U8] val => out.push("alias-cap-in-alias-definition", arr.size().string())
    end

type IG02Id[X] is X

class IG02A
  var n: U64 = 7

class IG02C[T: IG02A #read]
  var f: IG02Id[T] val
  new create(f': IG02Id[T] val) => f = f'
  fun box get(): IG02A val => f

primitive IG02Run
  fun apply(out: _SyncOut) =>
    let a: IG02A val = recover val IG02A end
    out.push("alias-cap-on-type-param-case-split", IG02C[IG02A ref](a).get().n.string())
    out.push("alias-cap-on-type-param-case-split", IG02C[IG02A box](a).get().n.string())
    out.push("alias-cap-on-type-param-case-split", IG02C[IG02A val](a).get().n.string())

type IG03Id[X] is X

class IG03C[A: Any val]
  fun f(x: IG03Id[A] val): A => x

primitive IG03Run
  fun apply(out: _SyncOut) =>
    out.push("alias-cap-on-type-param-redundant", IG03C[String].f("hello"))

interface val IG04Make
  new val create()

interface val IG04HasName
  fun name_ig04(): String

class val IG04Point is IG04HasName
  new val create() => None
  fun name_ig04(): String => "p"

trait IG04M
  fun f[V: IG04Make val](v: V): String

class IG04R1 is IG04M
  new create() => None
  fun f[V: IG04Make val](v: V): String =>
    V.create()
    "R1"

class IG04R2 is IG04M
  new create() => None
  fun f[V: IG04Make val](v: V): String =>
    V.create()
    "R2"

trait IG04T[A: IG04Make val, B: IG04Make val]
  fun g(m: IG04M, a: A): String =>
    iftype A <: IG04HasName then m.f(a) else "else" end

class IG04K[Y: IG04Make val] is IG04T[Y, Y]
  new create() => None

primitive IG04Run
  fun apply(out: _SyncOut) =>
    out.push("generic-call-in-inherited-iftype-reaches-receivers", IG04K[IG04Point].g(IG04R1, IG04Point))
    out.push("generic-call-in-inherited-iftype-reaches-receivers", IG04K[IG04Point].g(IG04R2, IG04Point))

interface val IG05Make
  new val create()

trait val IG05AnyResult[X: Any val]
  fun f[A: Any val](x: U8): X
  fun g[A: Any val](): X

trait val IG05NeedsConcreteX[X: Any val]
  fun f[A: IG05Make val](x: U8): X
  fun g[A: IG05Make val](): X

trait val IG05NeedsConcrete
  fun f[A: IG05Make val](x: U8): U8
  fun g[A: IG05Make val](): U8 =>
    A.create()
    0

interface val IG05HasString
  fun string_ig05(): String

class val IG05NoString

trait val IG05NeedsStringX[X: Any val]
  fun h[A: IG05HasString val](x: U8): X

trait val IG05NeedsString
  fun h[A: IG05HasString val](x: U8): U8

trait val IG05AnyResult2[X: Any val]
  fun h[A: Any val](x: U8): X

trait val IG05Specialized[X: Any val]
  fun s[A: IG05Make val](x: U8): (U8 | None)
  fun s[A: IG05Make val](x: U8): U8 iftype X <: U8

trait val IG05AnyArgument
  fun s[A: Any val](x: U8): (U8 | None)

trait val IG05Other
  fun other(): U8

trait val IG05NestedConcreteX[X: Any val]
  fun k[A: IG05Make val](x: U8): X

trait val IG05NestedConcrete
  fun k[A: IG05Make val](x: U8): U8

trait val IG05NestedAny[X: Any val]
  fun k[A: Any val](x: U8): X

type IG05Nested[X: Any val] is
  (IG05NestedConcreteX[X] & IG05NestedConcrete & IG05NestedAny[X])

class val IG05Both is
  ( IG05AnyResult[(U8 | None)] & IG05NeedsConcreteX[(U8 | None)] & IG05NeedsConcrete
  & IG05AnyResult2[(U8 | None)] & IG05NeedsStringX[(U8 | None)] & IG05NeedsString
  & IG05Specialized[U8] & IG05AnyArgument & IG05Other
  & IG05NestedConcreteX[(U8 | None)] & IG05NestedConcrete & IG05NestedAny[(U8 | None)] )
  new val create() => None
  fun f[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun g[A: Any val](): U8 => 7
  fun h[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun k[A: Any val](x: (U8 | None)): U8 => add1(x)
  fun other(): U8 => 0
  fun s[A: Any val](x: (U8 | None)): U8 => add1(x)

  fun add1(x: (U8 | None)): U8 =>
    match x | let n: U8 => n + 1 else 0 end

class val IG05AlsoNested is
  ( IG05Other & IG05NestedConcreteX[(U8 | None)] & IG05NestedConcrete
  & IG05NestedAny[(U8 | None)] )
  new val create() => None
  fun k[A: Any val](x: (U8 | None)): U8 => 8
  fun other(): U8 => 0

primitive IG05Calls[X: Any val]
  fun f1(b: (IG05NeedsConcreteX[X] & IG05NeedsConcrete & IG05AnyResult[X])): X =>
    b.f[(U8 | None)](6)
  fun f2(b: (IG05AnyResult[X] & IG05NeedsConcrete & IG05NeedsConcreteX[X])): X =>
    b.f[(U8 | None)](6)
  fun g1(b: (IG05NeedsConcreteX[X] & IG05NeedsConcrete & IG05AnyResult[X])): X =>
    b.g[(U8 | None)]()
  fun g2(b: (IG05AnyResult[X] & IG05NeedsConcrete & IG05NeedsConcreteX[X])): X =>
    b.g[(U8 | None)]()
  fun h1(b: (IG05NeedsStringX[X] & IG05NeedsString & IG05AnyResult2[X])): X =>
    b.h[IG05NoString](6)
  fun h2(b: (IG05AnyResult2[X] & IG05NeedsString & IG05NeedsStringX[X])): X =>
    b.h[IG05NoString](6)
  fun s1(b: (IG05Specialized[X] & IG05AnyArgument)): (U8 | None) =>
    b.s[(U8 | None)](6)
  fun s2(b: (IG05AnyArgument & IG05Specialized[X])): (U8 | None) =>
    b.s[(U8 | None)](6)
  fun n1(b: ((IG05NeedsConcreteX[X] & IG05NeedsConcrete) & IG05AnyResult[X])): X =>
    b.f[(U8 | None)](6)
  fun n2(b: (IG05AnyResult[X] & (IG05NeedsConcrete & IG05NeedsConcreteX[X]))): X =>
    b.f[(U8 | None)](6)

  fun o1(b: (IG05Other & IG05Nested[X])): X => b.k[(U8 | None)](6)
  fun o2(b: (IG05Nested[X] & IG05Other)): X => b.k[(U8 | None)](6)

class IG05C

interface IG05Accepts[Y: Any #any]
  fun tag accept_ig05(y: Y)

class IG05Cell[Y: Any #any]
  new create() => None
  fun tag accept_ig05(y: Y) => None

trait IG05FromThis[X: Any #any]
  fun f[A: IG05Accepts[this->X] tag](a: A, name: String): String

trait IG05FromThis2[X: Any #any]
  fun f[A: IG05Accepts[this->X] tag](a: A, name: String): String

class IG05Receiver is (IG05FromThis[IG05C ref] & IG05FromThis2[IG05C ref])
  new create() => None
  fun f[A: IG05Accepts[this->IG05C ref] tag](a: A, name: String): String => name

primitive IG05Receivers
  fun r(x: (IG05FromThis[IG05C ref] & IG05FromThis2[IG05C ref])): String =>
    x.f[IG05Cell[IG05C ref] tag](IG05Cell[IG05C ref], "ref")

  fun v(x: (IG05FromThis[IG05C ref] val & IG05FromThis2[IG05C ref] val)): String =>
    x.f[IG05Cell[IG05C val] tag](IG05Cell[IG05C val], "val")

  fun b(x: (IG05FromThis[IG05C ref] box & IG05FromThis2[IG05C ref] box)): String =>
    x.f[IG05Cell[IG05C box] tag](IG05Cell[IG05C box], "box")

interface tag IG05Creatable
  new tag create()

trait IG05FromIsoX[X: Any val]
  fun f[A: (IG05Creatable & IG05Accepts[this->IG05C ref] tag)](name: String): X

trait IG05NeedsCreate
  fun f[A: (IG05Creatable & IG05Accepts[this->IG05C ref] tag)](name: String): String =>
    A.create()
    "needs create"

trait IG05FromIso[X: Any val]
  fun f[A: IG05Accepts[this->IG05C ref] tag](name: String): X

class IG05IsoReceiver is
  (IG05FromIsoX[(String | None)] & IG05NeedsCreate & IG05FromIso[(String | None)])
  new create() => None
  fun f[A: IG05Accepts[this->IG05C ref] tag](name: String): String => name

primitive IG05IsoCalls[X: Any val]
  fun i(x: (IG05FromIsoX[X] iso & IG05NeedsCreate iso & IG05FromIso[X] iso)): X =>
    x.f[IG05Accepts[IG05C ref] tag]("iso")

primitive IG05Run
  fun apply(out: _SyncOut) =>
    let both = IG05Both
    let results: Array[(U8 | None)] =
      [ IG05Calls[(U8 | None)].f1(both); IG05Calls[(U8 | None)].f2(both)
        IG05Calls[(U8 | None)].g1(both); IG05Calls[(U8 | None)].g2(both)
        IG05Calls[(U8 | None)].h1(both); IG05Calls[(U8 | None)].h2(both)
        IG05Calls[U8].s1(both); IG05Calls[U8].s2(both)
        IG05Calls[(U8 | None)].n1(both); IG05Calls[(U8 | None)].n2(both)
        IG05Calls[(U8 | None)].o1(both); IG05Calls[(U8 | None)].o2(both)
        IG05Calls[(U8 | None)].o1(IG05AlsoNested) ]

    for result in results.values() do
      out.push("generic-call-on-intersection-dispatches-to-receiver", match result | let n: U8 => n.string() else "none" end)
    end

    let receiver = IG05Receiver
    out.push("generic-call-on-intersection-dispatches-to-receiver", IG05Receivers.r(receiver))
    out.push("generic-call-on-intersection-dispatches-to-receiver", IG05Receivers.v(recover val IG05Receiver end))
    out.push("generic-call-on-intersection-dispatches-to-receiver", IG05Receivers.b(receiver))

    match IG05IsoCalls[(String | None)].i(recover iso IG05IsoReceiver end)
    | let name: String => out.push("generic-call-on-intersection-dispatches-to-receiver", name)
    | None => out.push("generic-call-on-intersection-dispatches-to-receiver", "none")
    end

interface val IG06Make
  new val create()
  fun name_ig06(): String

class val IG06P1 is IG06Make
  new val create() => None
  fun name_ig06(): String => "P1"

interface IG06First
  fun ref m_ig06[T: IG06Make val](a: U32 = 1): U32
  fun ref only_first_ig06[T: IG06Make val](a: U32 = 1): U32
  fun ref type_name_ig06[T: IG06Make val = IG06P1](): String

interface IG06Second[Z: Any val]
  fun ref m_ig06[T: Z](b: U32 = 2): U32
  fun ref only_first_ig06[T: Z](a: U32): U32
  fun ref type_name_ig06[T: Z](): String

class IG06Both
  fun ref m_ig06[T: Any val](a: U32 = 3): U32 => a
  fun ref only_first_ig06[T: Any val](a: U32 = 3): U32 => a
  fun ref type_name_ig06[T: Any val](): String =>
    iftype T <: IG06P1 then "P1" else "other" end

primitive IG06Run
  fun apply(out: _SyncOut) =>
    let both: (IG06First & IG06Second[IG06Make val]) = IG06Both
    out.push("generic-call-on-intersection-keeps-first-of-equal-methods", both.m_ig06[IG06P1]().string())
    out.push("generic-call-on-intersection-keeps-first-of-equal-methods", both.only_first_ig06[IG06P1]().string())
    out.push("generic-call-on-intersection-keeps-first-of-equal-methods", both.type_name_ig06())

interface val IG07Make
  new val create()

trait val IG07Takes[X: Any val]
  fun f[A: X](): String

trait val IG07NeedsConcrete
  fun f[A: IG07Make val](): String =>
    A.create()
    "needs concrete"

class val IG07Other is IG07NeedsConcrete
  new val create() => None

class val IG07Box[X: Any val]
  new val create() => None

trait val IG07TakesAny
  fun f[A: Any val](): String

class val IG07Both is (IG07TakesAny & IG07Takes[IG07Make val] & IG07NeedsConcrete)
  new val create() => None
  fun f[A: Any val](): String => "any argument"

trait tag IG07TakesTag[X: Any val]
  be f[A: X](out: OutStream)

trait tag IG07NeedsConcreteTag
  be f[A: IG07Make val](out: OutStream) =>
    A.create()
    out.print("needs concrete")

actor IG07OtherActor is IG07NeedsConcreteTag

actor IG07BothActor is (IG07TakesTag[IG07Make val] & IG07NeedsConcreteTag)
  be f[A: Any val](out: OutStream) => out.print("any argument")

actor IG07SlotOut is OutStream
  let _collector: _Collector
  new create(collector: _Collector) => _collector = collector
  be print(data: ByteSeq) => _collector.record(0, "generic-call-on-intersection-with-member-that-cannot-take-type-argument", String.from_array(match data | let s: String => s.array() | let a: Array[U8] val => a end))
  be printv(data: ByteSeqIter) => None
  be write(data: ByteSeq) => None
  be writev(data: ByteSeqIter) => None
  be flush() => None

primitive IG07Run
  fun apply(out: _SyncOut, collector: _Collector) =>
    let other: IG07NeedsConcrete = IG07Other
    let both: (IG07Takes[IG07Make val] & IG07NeedsConcrete) = IG07Both
    out.push("generic-call-on-intersection-with-member-that-cannot-take-type-argument", both.f[IG07Make val]())

    let both_any: (IG07TakesAny & IG07NeedsConcrete) = IG07Both
    out.push("generic-call-on-intersection-with-member-that-cannot-take-type-argument", both_any.f[(IG07Box[U8] | IG07Box[U16])]())

    let other_actor: IG07NeedsConcreteTag = IG07OtherActor
    let both_actor: (IG07TakesTag[IG07Make val] & IG07NeedsConcreteTag) = IG07BothActor
    both_actor.f[IG07Make val](IG07SlotOut(collector))

interface val IG08Make
  new val create()

primitive IG08P1
primitive IG08P2

class val IG08W[Z: Any val] is IG08Make
  new val create() => None

type IG08Two[X: Any val, Y: Any val] is (X | Y)
type IG08Same is IG08Two[IG08W[(IG08P1 | IG08P2)], IG08W[(IG08P2 | IG08P1)]]

trait IG08M[X: Any val]
  fun g[A: X](): String

class IG08C is IG08M[IG08W[(IG08P1 | IG08P2)]]
  new create() => None
  fun g[A: IG08W[(IG08P1 | IG08P2)]](): String =>
    A.create()
    "C"

class IG08D is IG08M[IG08W[(IG08P1 | IG08P2)]]
  new create() => None
  fun g[A: IG08W[(IG08P1 | IG08P2)]](): String =>
    (A).create()
    let make = (A)~create()
    make()
    "D"

trait IG08N
  fun g[A: IG08Make val](): String

class IG08OnlyN is IG08N
  new create() => None
  fun g[A: IG08Make val](): String =>
    A.create()
    "OnlyN"

class IG08Both is (IG08M[IG08Make val] & IG08N)
  new create() => None
  fun g[A: Any val](): String => "Both"

primitive IG08Run
  fun apply(out: _SyncOut) =>
    let m: IG08M[IG08W[(IG08P1 | IG08P2)]] = IG08C
    out.push("generic-call-with-union-of-one-concrete-type", m.g[IG08Same]())
    out.push("generic-call-with-union-of-one-concrete-type", params[IG08W[(IG08P1 | IG08P2)], IG08W[(IG08P1 | IG08P2)], IG08W[(IG08P2 | IG08P1)]](IG08C))
    out.push("generic-call-with-union-of-one-concrete-type", params[IG08W[(IG08P1 | IG08P2)], IG08W[(IG08P1 | IG08P2)], IG08W[(IG08P2 | IG08P1)]](IG08D))
    out.push("generic-call-with-union-of-one-concrete-type", narrowed[IG08Same](IG08C))
    out.push("generic-call-with-union-of-one-concrete-type", narrowed[IG08Same](IG08D))

    let n: IG08N = IG08OnlyN
    out.push("generic-call-with-union-of-one-concrete-type", n.g[IG08W[IG08P1]]())
    let both: (IG08M[IG08Make val] & IG08N) = IG08Both
    out.push("generic-call-with-union-of-one-concrete-type", both.g[IG08Same]())

  fun params[X: Any val, Y: X, Z: X](m: IG08M[X]): String =>
    m.g[(Y | Z)]()

  fun narrowed[T: Any val](m: IG08M[IG08W[(IG08P1 | IG08P2)]]): String =>
    iftype T <: IG08Same then m.g[T]() else "not narrowed" end

interface val IG09Get[A: Any val]
  fun get_ig09(): A

primitive IG09Seven
  fun get_ig09(): U8 => 7

primitive IG09P
  fun isect[B: Any val, C: Any val](x: (IG09Get[B] & IG09Get[C])): String =>
    match x
    | let z: IG09Get[B] => "isect"
    end

primitive IG09Run
  fun apply(out: _SyncOut) =>
    out.push("generic-intersection-of-repeated-type-argument", IG09P.isect[U8, U8](IG09Seven))

class IG10G[A: Stringable val]
  new create() => None
  fun f[Z: Any val](z: Z): {(): String} val =>
    let tag' = iftype A <: U8 then "u8 " else "" end
    iftype Z <: Array[A] val then
      {()(z): String =>
        try tag' + "first " + z(0)?.string() else "empty" end} val
    else
      {(): String => "no"} val
    end

primitive IG10Run
  fun apply(out: _SyncOut) =>
    out.push("generic-lambda-captures-value-narrowed-to-type-argument", IG10G[U8].f[Array[U8] val]([as U8: 3])())
    out.push("generic-lambda-captures-value-narrowed-to-type-argument", IG10G[String].f[Array[String] val](["t"])())

interface IG11I
  fun f_ig11[X: Any val](x: X): U8 => 0
  fun f_ig11[X: Any val](x: X): U8 iftype X <: (U32 val | U16 val) => 1

interface IG11J
  fun g_ig11(): U8

class IG11D
  fun f_ig11[X: Any val](x: X): U8 => 10
  fun f_ig11[X: Any val](x: X): U8 iftype X <: (U32 val | U16 val) => 11
  fun g_ig11(): U8 => 3

interface IG11DGroup
  fun f_ig11[X: Any val](x: X): U8
  fun f_ig11[X: Any val](x: X): U8 iftype X <: (U32 val | U16 val)

interface IG11K
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8 => 0
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: ReadSeq[B] val =>
    1

class IG11E
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8 => 20
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: ReadSeq[B] val =>
    21
  fun g_ig11(): U8 => 4

interface IG11EGroup
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8
  fun f_ig11[A: Any val, B: Any val](a: A, b: B): U8 iftype A <: ReadSeq[B] val

interface IG11L[X: Any val]
  fun f_ig11[A: Any val](a: A): U8 => 0
  fun f_ig11[A: Any val](a: A): U8 iftype A <: Array[X] val => 1

class IG11F[X: Any val]
  fun f_ig11[A: Any val](a: A): U8 => 30
  fun f_ig11[A: Any val](a: A): U8 iftype A <: Array[X] val => 31

class IG11G
  fun f_ig11[P: Any val, Q: Any val](a: P, b: Q): U8 => 40
  fun f_ig11[P: Any val, Q: Any val](a: P, b: Q): U8 iftype P <: ReadSeq[Q] val =>
    41
  fun g_ig11(): U8 => 5

interface IG11GGroup
  fun f_ig11[P: Any val, Q: Any val](a: P, b: Q): U8
  fun f_ig11[P: Any val, Q: Any val](a: P, b: Q): U8 iftype P <: ReadSeq[Q] val

interface IG11M
  fun f_ig11[A: Any val](a: A): U8 => 0
  fun f_ig11[A: Any val](a: A): U8 iftype A <: Stringable val => 1

class IG11H
  fun f_ig11[A: Any val](a: A): U8 => 50
  fun f_ig11[A: Any val](a: A): U8 iftype A <: Stringable val => 51

primitive IG11Run
  fun apply(out: _SyncOut) =>
    let i: IG11I = IG11D
    if i.f_ig11[U32](1) != 11 then out.exit("generic-specialization-structural-subtype", 1); return end
    if i.f_ig11[U8](1) != 10 then out.exit("generic-specialization-structural-subtype", 2); return end
    let dj: (IG11DGroup & IG11J) = IG11D
    let i2: IG11I = dj
    if i2.f_ig11[U16](1) != 11 then out.exit("generic-specialization-structural-subtype", 3); return end
    let k: IG11K = IG11E
    let arr: Array[U8] val = recover val [1] end
    if k.f_ig11[Array[U8] val, U8](arr, 1) != 21 then out.exit("generic-specialization-structural-subtype", 4); return end
    if k.f_ig11[U8, U8](1, 1) != 20 then out.exit("generic-specialization-structural-subtype", 5); return end
    let ej: (IG11EGroup & IG11J) = IG11E
    let k2: IG11K = ej
    if k2.f_ig11[Array[U8] val, U8](arr, 1) != 21 then out.exit("generic-specialization-structural-subtype", 6); return end
    let l: IG11L[U8] = IG11F[U8]
    if l.f_ig11[Array[U8] val](arr) != 31 then out.exit("generic-specialization-structural-subtype", 7); return end
    if l.f_ig11[U8](1) != 30 then out.exit("generic-specialization-structural-subtype", 8); return end
    let k3: IG11K = IG11G
    if k3.f_ig11[Array[U8] val, U8](arr, 1) != 41 then out.exit("generic-specialization-structural-subtype", 9); return end
    if k3.f_ig11[U8, U8](1, 1) != 40 then out.exit("generic-specialization-structural-subtype", 10); return end
    let gj: (IG11GGroup & IG11J) = IG11G
    let k4: IG11K = gj
    if k4.f_ig11[Array[U8] val, U8](arr, 1) != 41 then out.exit("generic-specialization-structural-subtype", 11); return end
    let m: IG11M = IG11H
    if m.f_ig11[String]("s") != 51 then out.exit("generic-specialization-structural-subtype", 12); return end
    if m.f_ig11[Array[U8] val](arr) != 50 then out.exit("generic-specialization-structural-subtype", 13); return end
    out.push("generic-specialization-structural-subtype", "ok")

class IG12Wrapper[A: Any val]
  let _a: A
  new create(a: A) => _a = a
  fun get(): A => _a

primitive IG12Run
  fun apply(out: _SyncOut) =>
    let w = IG12Wrapper("hello")
    let s: String val = w.get()

    let w2 = IG12Wrapper.create(U8(42))
    let n: U8 = w2.get()
    out.push("generic-type-inference-constructor", "ok")

trait IG13Base[T: Stringable val]
  fun value(): T

trait IG13Mid1 is IG13Base[String]

trait IG13Mid2 is IG13Mid1

class val IG13Impl is IG13Mid2
  fun value(): String => "deep"

primitive IG13Runner
  fun run[T: Stringable val](b: IG13Base[T] val): String =>
    b.value().string()

primitive IG13Run
  fun apply(out: _SyncOut) =>
    let result = IG13Runner.run(IG13Impl)
    out.push("generic-type-inference-deep-trait-chain", result)

primitive IG14Bar
  fun foo[A: Any val = U8](a: A): A => a

primitive IG14Run
  fun apply(out: _SyncOut) =>
    let x: U8 = IG14Bar.foo(U8(42))
    out.push("generic-type-inference-default-kept", "ok")

trait IG15Base[T: Stringable val]
  fun value(): T

trait IG15Middle[T: Stringable val] is IG15Base[T]

class val IG15Impl is IG15Middle[String]
  fun value(): String => "generic"

primitive IG15Runner
  fun run[T: Stringable val](b: IG15Base[T] val): String =>
    b.value().string()

primitive IG15Run
  fun apply(out: _SyncOut) =>
    let result = IG15Runner.run(IG15Impl)
    out.push("generic-type-inference-generic-intermediate-trait", result)

trait IG16Base[T: Stringable val]
  fun value(): T

trait IG16Middle is IG16Base[String]

class val IG16Impl is IG16Middle
  fun value(): String => "inferred"

primitive IG16Runner
  fun run[T: Stringable val](b: IG16Base[T] val): String =>
    b.value().string()

primitive IG16Run
  fun apply(out: _SyncOut) =>
    let result = IG16Runner.run(IG16Impl)
    out.push("generic-type-inference-intermediate-trait", result)

primitive IG17Bar
  fun foo[A: Any val](a: A, f: {(A): A} val): A =>
    f(a)

primitive IG17Run
  fun apply(out: _SyncOut) =>
    let x: U8 = IG17Bar.foo(U8(42), {(x: U8): U8 => x + 1})
    out.push("generic-type-inference-lambda", "ok")

primitive IG18Bar
  fun foo[A: Any val](a: A): A => a

  fun two[A: Any val, B: Any val](a: A, b: B): A => a

primitive IG18Run
  fun apply(out: _SyncOut) =>
    let x: U8 = IG18Bar.foo(U8(42))
    let y: U8 = IG18Bar.two(U8(1), "hello")
    out.push("generic-type-inference-method", "ok")

primitive IG19P
  fun f[A: Any val, B: Any val](a: A, b: B, c: Bool): (A | B) => if c then a else b end
  fun g[B: Any val](a: U8, b: B, c: Bool): B => match IG19P.f[U8, B](a, b, c) | let x: B => x else b end
primitive IG19Run
  fun apply(out: _SyncOut) =>
    let v: U8 = IG19P.g[U8](1, 2, true)
    out.push("generic-union-of-one-machine-word", v.string())

primitive IG20P
  fun matched[B: Any val, C: Any val](b: B, c: C): String =>
    let x: (B | C) = b
    match x
    | let y: B => "B"
    else "other" end

  fun iterated[B: Stringable val, C: Stringable val](b: B, c: C): String =>
    let out = recover trn String end
    let xs: Array[(B | C)] = [b; c; b]
    for x in xs.values() do
      out.append(x.string())
    end
    consume out

primitive IG20Run
  fun apply(out: _SyncOut) =>
    out.push("generic-union-of-repeated-type-argument", IG20P.matched[U8, U8](1, 2))
    out.push("generic-union-of-repeated-type-argument", IG20P.iterated[U8, U8](1, 2))

class IG21Holder[B: Any val, C: Any val]
  let _x: (B | C)
  new create(b: B) => _x = b
  fun get(): (this->B | this->C) => _x
  fun name(): String =>
    match get()
    | let y: B => "field"
    else "other" end

primitive IG21Run
  fun apply(out: _SyncOut) =>
    out.push("generic-union-through-viewpoint", IG21Holder[U8, U8](1).name())

primitive IG22P
trait val IG22Foo[A: Any val]
  fun f(): String => "other"
  fun w(): IG22Foo[(A | None)] val => IG22L[A]
class val IG22L[A: Any val] is IG22Foo[(A | None)]
  new val create() => None
class val IG22Baz is IG22Foo[(IG22P | None)]
  new val create() => None
primitive IG22Run
  fun apply(out: _SyncOut) => out.push("generic-union-type-argument-does-not-grow", IG22Baz.w().f() + " " + IG22Baz.w().w().f())

primitive IG23P
  fun parameter_first[B: Any val](b: B): String =>
    let x: (B | U8) = b
    match x
    | let y: U8 => "written"
    else "other" end

  fun written_first[B: Any val](b: B): String =>
    let x: (U8 | B) = b
    match x
    | let y: U8 => "written"
    else "other" end

primitive IG23Run
  fun apply(out: _SyncOut) =>
    out.push("generic-union-with-written-member", IG23P.parameter_first[U8](1))
    out.push("generic-union-with-written-member", IG23P.written_first[U8](1))

interface IG24I
  fun i_ig24(): None

class IG24A
  fun i_ig24(): None => None

interface IG24J1
  fun m_ig24[X: IG24A ref](): None

interface IG24J2
  fun h_ig24(): IG24I box

class IG24C
  fun m_ig24[X: IG24I box](): None => None
  fun h_ig24(): IG24A ref => IG24A

interface IG24K
  fun g1_ig24(): (IG24J1 | IG24C)
  fun g2_ig24(): IG24J2

class IG24D
  fun g1_ig24(): IG24C => IG24C
  fun g2_ig24(): IG24C => IG24C

primitive IG24Run
  fun apply(out: _SyncOut) =>
    let k: IG24K = IG24D
    let j: IG24J2 = k.g2_ig24()
    j.h_ig24().i_ig24()
    out.push("interface-subtype-after-failed-constraint", "ok")

trait val IG25Bar
  fun bar(): String

trait val IG25Qux

class val IG25Baz is (IG25Bar & IG25Qux)
  new val create() => None
  fun bar(): String => "bar"

class val IG25Q is IG25Bar
  new val create() => None
  fun bar(): String => "q"

primitive IG25P
  fun f[A: IG25Bar val](a: A, c: Bool): String =>
    let x: ((IG25Bar val & IG25Qux val) | A) = if c then IG25Baz else a end
    x.bar()

primitive IG25Run
  fun apply(out: _SyncOut) =>
    out.push("intersection-subtype-of-union-member", IG25P.f[IG25Baz](IG25Baz, true))
    out.push("intersection-subtype-of-union-member", IG25P.f[IG25Q](IG25Q, false))

class IG26Holder[A]
  let pair: (A, A)

  new create(a: A, b: A) =>
    pair = (consume a, consume b)

class IG26Cell[A]
  var item: A

  new create(a: A) =>
    item = consume a

primitive IG26Take
  fun first[A: Any #any](h: IG26Holder[A] iso): (String iso^ | None) =>
    let p = (consume h).pair
    iftype A <: String iso then
      (consume p)._1
    else
      None
    end

  fun item[T: IG26Holder[U8] iso, A: Any ref](c: IG26Cell[A] iso): T^->A =>
    (consume c).item

class IG26Runner
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out

    match IG26Take.first[String iso](
      recover IG26Holder[String iso]("one".clone(), "two".clone()) end)
    | let s: String iso =>
      s.append(" is mutable")
      _out.push("narrow-pair-after-consuming-read", consume s)
    end

    match IG26Take.first[String ref](
      recover IG26Holder[String ref](String, String) end)
    | None => _out.push("narrow-pair-after-consuming-read", "a pair of refs gives nothing")
    end

    let unique: String iso =
      IG26Take.item[IG26Holder[U8] iso, String ref](
        recover IG26Cell[String ref]("three".clone()) end)
    unique.append(" is mutable")
    _out.push("narrow-pair-after-consuming-read", consume unique)

    (let a: String val, let b: String val) =
      IG26Take.item[IG26Holder[U8] iso, (String ref, String ref)](
        recover
          let s: String ref = "four".clone()
          IG26Cell[(String ref, String ref)]((s, s))
        end)
    _out.push("narrow-pair-after-consuming-read", a + " and " + b + " are the same: " + (a is b).string())

primitive IG26Run
  fun apply(out: _SyncOut) =>
    IG26Runner(out)

type IG27A[X1, X2, X3, X4] is (X1 | Array[IG27A[X2, X3, X4, X1]])
type IG27A2[X1, X2, X3, X4] is (X1 | Array[IG27A2[X2, X3, X4, X1]])

primitive IG27Run
  fun apply(out: _SyncOut) =>
    let a: IG27A[U8, U16, U32, U64] = U8(1)
    let b: IG27A2[U8, U16, U32, U64] = a
    out.push("recursive-alias-rotating-type-arguments", "ok")

type IG28A[X1, X2] is (X1 | Array[IG28A[X2, X1]])
type IG28A2[X1, X2] is (X1 | Array[IG28A2[X2, X1]])

primitive IG28Run
  fun apply(out: _SyncOut) =>
    let a: IG28A[U8, U16] = U8(1)
    let b: IG28A2[U8, U16] = a
    out.push("recursive-alias-swapping-type-arguments", "ok")

class IG29Counter
  var _count: U64 = 0

  fun ref bump() =>
    _count = _count + 1

  fun box current(): U64 =>
    _count

type _IG29CounterAlias is IG29Counter
type _IG29ChainedCounter is _IG29CounterAlias

primitive IG29Run
  fun apply(out: _SyncOut) =>
    let c: _IG29ChainedCounter = IG29Counter

    c.bump()
    c.bump()
    c.bump()

    if c.current() == 3 then
      out.exit("type-alias-chained-class-cap", 1)
    end

class IG30Foo
  let _v: U64

  new create(v: U64) =>
    _v = v

  fun value(): U64 =>
    _v

type _IG30FooAlias is IG30Foo
type _IG30ChainedFoo is _IG30FooAlias

primitive IG30Run
  fun apply(out: _SyncOut) =>
    let a: _IG30ChainedFoo = a.create(42)
    if a.value() == 42 then
      out.exit("type-alias-chained-self-construction", 1)
    end

interface _IG32Fn
  fun apply(x: U64): U64

type _IG32FnAlias is _IG32Fn

primitive IG32Run
  fun apply(out: _SyncOut) =>
    let f: _IG32FnAlias = {(x) => x + 1}
    if f(41) == 42 then
      out.exit("type-alias-lambda-infer", 1)
    end

interface _IG33Fn
  fun apply(x: U32): U32

type _IG33FnAlias is _IG33Fn

primitive IG33Run
  fun apply(out: _SyncOut) =>
    let f: _IG33FnAlias = {(x) => x + 1} ref
    if f(41) == 42 then
      out.exit("type-alias-lambda-infer-explicit-cap", 1)
    end

interface _IG34Fn1
  fun apply(x: I64): I64

interface _IG34Fn2
  fun apply(x: I64, y: I64): I64

type _IG34FnEither is (_IG34Fn1 | _IG34Fn2)

primitive IG34Run
  fun apply(out: _SyncOut) =>
    let f: _IG34FnEither = {(x) => x + 1}
    match f
    | let g: _IG34Fn1 => if g(41) == 42 then out.exit("type-alias-lambda-infer-union-filter", 1) end
    | let _: _IG34Fn2 => None
    end

interface _IG35HasA
  fun a_ig35(): U64
interface _IG35HasB
  fun b_ig35(): U64
interface _IG35HasC
  fun c_ig35(): U64

type _IG35Pair is (_IG35HasB & _IG35HasC)
type _IG35Triple is (_IG35HasA & _IG35Pair)

class _IG35Impl
  fun a_ig35(): U64 => 1
  fun b_ig35(): U64 => 2
  fun c_ig35(): U64 => 3

primitive IG35Run
  fun apply(out: _SyncOut) =>
    let x: _IG35Triple = _IG35Impl
    let y = x
    if (y.a_ig35() + y.b_ig35() + y.c_ig35()) == 6 then
      out.exit("type-alias-nested-isect-infer", 1)
    end

primitive _IG36A
primitive _IG36B
primitive _IG36C

type _IG36Pair is (_IG36B | _IG36C)
type _IG36Triple is (_IG36A | _IG36Pair)

primitive IG36Run
  fun apply(out: _SyncOut) =>
    let x: _IG36Triple = _IG36A
    let y = x
    match y
    | _IG36A => out.exit("type-alias-nested-union-infer", 1)
    | _IG36B => None
    | _IG36C => None
    end

type _IG37Count is U64

primitive IG37Run
  fun apply(out: _SyncOut) =>
    let x: _IG37Count = U64(42)
    let y = x
    if y == 42 then
      out.exit("type-alias-nominal-infer", 1)
    end

interface _IG38HasA
  fun a_ig38(): U64
interface _IG38HasB
  fun b_ig38(): U64
interface _IG38HasC
  fun c_ig38(): U64

type _IG38Triple is (_IG38HasA & _IG38HasB & _IG38HasC)

class _IG38Impl
  fun a_ig38(): U64 => 1
  fun b_ig38(): U64 => 2
  fun c_ig38(): U64 => 3

primitive IG38Run
  fun apply(out: _SyncOut) =>
    let x: _IG38Triple = _IG38Impl
    let y = x
    if (y.a_ig38() + y.b_ig38() + y.c_ig38()) == 6 then
      out.exit("type-alias-triple-isect-infer", 1)
    end

primitive _IG39A
primitive _IG39B
primitive _IG39C

type _IG39Triple is (_IG39A | _IG39B | _IG39C)

primitive IG39Run
  fun apply(out: _SyncOut) =>
    let x: _IG39Triple = _IG39A
    let y = x
    match y
    | _IG39A => out.exit("type-alias-triple-union-infer", 1)
    | _IG39B => None
    | _IG39C => None
    end

class IG40C
  var n: U8 = 1
  fun box get(): U8 => n
  fun ref inc() => n = n + 1

class IG40D
  fun box get(): U8 => 5

primitive IG40Call[A: (IG40C trn | IG40D box)]
  fun apply(x: A): U8 => x.get()

primitive IG40Make[A: (IG40C ref | IG40C box)]
  fun apply(): A => IG40C
  fun same(c: IG40C ref): A => c

primitive IG40Narrow[A: IG40C #any]
  fun apply(c: IG40C ref): U8 =>
    iftype A <: (IG40C ref | IG40C box) then
      let a: A = c
      a.get()
    else
      100
    end

primitive IG40Run
  fun apply(out: _SyncOut) =>
    out.push("typeparam-union-constraint", IG40Call[IG40C trn](IG40C).string())
    out.push("typeparam-union-constraint", IG40Call[IG40D box](IG40D).string())
    out.push("typeparam-union-constraint", IG40Make[IG40C box]().get().string())
    let c: IG40C ref = IG40C
    let b = IG40Make[IG40C box].same(c)
    c.inc()
    out.push("typeparam-union-constraint", b.get().string())
    out.push("typeparam-union-constraint", IG40Narrow[IG40C box](c).string())
    out.push("typeparam-union-constraint", IG40Narrow[IG40C val](c).string())

primitive IG41Run
  fun apply(out: _SyncOut) =>
    let with_a: IG41Holder[IG41A] = IG41Holder[IG41A](IG41A(1))
    out.push("viewpoint-of-union-constraint", IG41Show(with_a.get()))

    let with_none: IG41Holder[None] = IG41Holder[None](None)
    out.push("viewpoint-of-union-constraint", IG41Show(with_none.get()))

    let shared: IG41Holder[IG41A] val = recover IG41Holder[IG41A](IG41A(2)) end
    out.push("viewpoint-of-union-constraint", IG41Show(shared.get()))

    let read_only: IG41Holder[(IG41A | None)] box = IG41Holder[(IG41A | None)](IG41A(3))
    out.push("viewpoint-of-union-constraint", IG41Show(read_only.get()))

    match with_a.get()
    | let a: IG41A => a.n = 4
    end
    out.push("viewpoint-of-union-constraint", IG41Show(with_a.get()))

class IG41A
  var n: U8
  new create(n': U8) => n = n'

class IG41Holder[U: (IG41A ref | None)]
  let _y: U
  new create(y: U) => _y = y
  fun get(): this->(IG41A | None) => _y

primitive IG41Show
  fun apply(x: (IG41A box | None)): String =>
    match x
    | let a: IG41A box => a.n.string()
    | None => "none"
    end

// The default type argument applies a capability to X through a type alias. If
// X is a tuple, the capability applies to its elements.
primitive IG42Run
  fun apply(out: _SyncOut) =>
    let items: Array[(String val, U8)] = [("a", 1); ("b", 2)]
    let holder: IG42Holder[(String ref, U8)] =
      IG42Holder[(String ref, U8)](items)
    for (name, n) in holder.items().values() do
      out.push("default-type-argument-with-tuple", name + n.string())
    end

type IG42Id[X] is X

class IG42Holder[X: Any #any, Y: Any #any = Array[IG42Id[X] val]]
  let _items: Y

  new create(items': Y) => _items = consume items'

  fun items(): this->Y => _items

// A capability on an alias applies to the elements of a tuple in it, and
// replaces a viewpoint. So a capture can have the capability that is written.
primitive IG43Run
  fun apply(out: _SyncOut, collector: _Collector) =>
    let item: IG43Item val = recover IG43Item(3) end
    let holder = IG43Holder[IG43Item ref]
    out.push("capability-on-alias-with-tuple", holder.show((item, 1)))
    out.push("capability-on-alias-with-tuple", holder.show(None))

    // The type is the same one at run time if it's written out.
    let entries: Any ref = Array[IG43Entry[IG43Item ref] val]
    match entries
    | let _: Array[((IG43Item val, U8) | None)] =>
      out.push("capability-on-alias-with-tuple", "same type")
    else
      out.push("capability-on-alias-with-tuple", "another type")
    end

    IG43Receiver.take((item, 2), collector)

// Each part of the parameter is a val, so it can be sent.
actor IG43Receiver
  be take(x: IG43Entry[IG43Item ref] val, collector: _Collector) =>
    collector.record(1, "capability-on-alias-in-message",
      IG43Holder[IG43Item ref].show(x))

type IG43Entry[A: Any #any] is (None | (box->A, U8))

class val IG43Item
  let n: U8

  new ref create(n': U8) => n = n'

class IG43Holder[A: IG43Item ref]
  fun show(x: IG43Entry[A] val): String =>
    match x
    | (let a: A val, let n: U8) => (a.n + n).string()
    | None => "none"
    end

// The lambda type gives the capability set to its type parameter through an
// alias. The type parameter can still be a type argument of a class.
primitive IG44Run
  fun apply(out: _SyncOut) =>
    let visit: IG44Visit[IG44Shape val] = IG44Count
    out.push("capability-set-from-alias-as-type-argument",
      visit[IG44Shape ref](IG44Box[IG44Shape ref]).string())

type IG44Id[X: Any #any] is X

type IG44Visit[X: Any #any] is {[A: IG44Id[X] #read](IG44Box[A]): U8}

class IG44Box[A: Any #any]
  new create() => None

interface IG44Shape
  fun box sides(): U8

class IG44Count
  fun apply[A: IG44Shape #read](a: IG44Box[A]): U8 => 7

// A recursive alias passes itself a type argument that no alias uses. The type
// argument gets larger at each level as it's written, but the type is the same.
primitive IG45Run
  fun apply(out: _SyncOut) =>
    out.push("unused-type-argument-that-grows",
      IG45Same[IG45List[U8], IG45List[String]]())
    out.push("unused-type-argument-that-grows",
      IG45Same[IG45List[U8], IG45Tree]())
    out.push("unused-type-argument-that-grows",
      IG45Same[IG45Nested[U8], IG45Tree]())
    out.push("unused-type-argument-that-grows",
      IG45Same[IG45Second[U8, String], IG45Second[U8, U8]]())
    let tree: IG45Tree = [as IG45Tree: [as IG45Tree: None]]
    out.push("unused-type-argument-that-grows", IG45Depth[U8](tree).string())

type IG45Second[X, Y] is (Y | None)
type IG45List[X] is (None | Array[IG45List[IG45Second[X, U8]]])
type IG45Tree is (None | Array[IG45Tree])
type IG45Passes[X] is (None | Array[IG45Passes[X]])
type IG45Nested[X] is (None | Array[IG45Nested[IG45Passes[X]]])

class IG45Box[A: Any #any]

primitive IG45Same[A: Any #any, B: Any #any]
  fun apply(): String =>
    let box': Any ref = IG45Box[A]
    match box'
    | let _: IG45Box[B] => "same type"
    else
      "another type"
    end

primitive IG45Depth[X]
  fun apply(list: IG45List[X]): USize =>
    match list
    | None => 0
    | let items: Array[IG45List[IG45Second[X, U8]]] =>
      try
        IG45Depth[IG45Second[X, U8]](items(0)?) + 1
      else
        1
      end
    end

// The value of an A can only have some of the types in its constraint. In
// `_in_bound` and `_as_argument`, it's an IG47C, because an IG47D isn't an
// IG47T2. In `_in_union`, an A that is an IG47T1 is a val.
primitive IG47Run
  fun apply(out: _SyncOut) =>
    out.push("value-with-a-union-in-its-constraint",
      _in_bound[IG47C, IG47C](IG47C(3)).string())
    out.push("value-with-a-union-in-its-constraint",
      _as_argument[IG47C, IG47C](IG47C(4)).string())
    out.push("value-with-a-union-in-its-constraint",
      _in_union[IG47C val](IG47C(5)).string())
    out.push("value-with-a-union-in-its-constraint",
      _in_union[IG47E ref](IG47E).string())

  fun _in_bound[S: (IG47C | IG47D), A: (S & IG47T2 val)](a: A): U8 =>
    let c: IG47C = a
    c.n

  fun _as_argument[S: (IG47C | IG47D), A: (S & IG47T2 val)](a: A): U8 =>
    _n(a)

  fun _n(c: IG47C): U8 => c.n

  fun _in_union[A: ((IG47T1 #any & Any val) | IG47E ref)](a: A): U8 =>
    let x: (IG47T1 val | IG47E ref) = a
    match x
    | let t: IG47T1 val => t.num()
    | let e: IG47E ref => e.inc()
    end

trait IG47T1
  fun num(): U8
trait IG47T2

class val IG47C is (IG47T1 & IG47T2)
  let n: U8
  new val create(n': U8) => n = n'
  fun num(): U8 => n + 10

class val IG47D is IG47T1
  let _s: String = "D"
  fun num(): U8 => _s.size().u8()

class IG47E
  var _n: U8 = 20
  fun ref inc(): U8 =>
    _n = _n + 1
    _n

// Interface subtyping stays transitive across union/intersection constraints,
// capability intersections, and unsatisfiable class intersections, so calling
// through the wider interface dispatches to the receiver's own method rather
// than another class's.
primitive IG48Run
  fun apply(out: _SyncOut) =>
    out.push("transitive-interface-subtyping-union-constraint",
      _call1(IG48R2).string() + " " + _call1(_large1(IG48R1)).string())

    out.push("transitive-interface-subtyping-cap-isect",
      _call2(IG48CapR2).string() + " " + _call2(_large2(IG48CapR1)).string())

    out.push("transitive-interface-subtyping-empty-isect",
      _call3(IG48EmpR2).string() + " " + _call3(_large3(IG48EmpR1)).string())

  fun _large1(s: IG48Small): IG48Large => s
  fun _call1(l: IG48Large): U8 => l.f[IG48C, IG48C]()

  fun _large2(s: IG48CapSmall): IG48CapLarge => s
  fun _call2(l: IG48CapLarge): U8 => l.f[IG48CapT1 box, IG48CapT1 box]()

  fun _large3(s: IG48EmpSmall): IG48EmpLarge => s
  fun _call3(l: IG48EmpLarge): U8 => l.g()

trait IG48T1
trait IG48T2
class val IG48C is (IG48T1 & IG48T2)
class val IG48D is IG48T1

interface val IG48Small
  fun f[A: (IG48C | IG48D), X: ((IG48C | IG48D) & IG48T2 val)](): U8

interface val IG48Large
  fun f[A: (IG48C | IG48D), X: (A & IG48T2 val)](): U8

class val IG48R1
  let _s: String = "abc"
  fun f[A: (IG48C | IG48D), X: IG48T2 val](): (U8 | String) => "not a U8"
  fun f[A: (IG48C | IG48D), X: IG48T2 val](): U8 iftype X <: IG48C =>
    _s.size().u8()

class val IG48R2
  let _n: U64 = 8
  fun f[A: (IG48C | IG48D), X: (A & IG48T2 val)](): U8 => _n.u8()

trait IG48CapT1

interface val IG48CapSmall
  fun f[A: IG48CapT1 #any*, X: (IG48CapT1 #any & Any #alias)](): U8

interface val IG48CapLarge
  fun f[A: IG48CapT1 #any*, X: (A! & Any box)](): U8

class val IG48CapR1
  let _s: String = "abc"
  fun f[A: IG48CapT1 #any*, X: IG48CapT1 #alias](): U8 => _s.size().u8()

class val IG48CapR2
  let _n: U64 = 8
  fun f[A: IG48CapT1 #any*, X: (A! & Any box)](): U8 => _n.u8()

class val IG48EmpC
  new val create() => None

class val IG48EmpD
  new val create() => None

interface val IG48EmpSmall
  fun f[A: IG48EmpC, B: IG48EmpD, X: (IG48EmpC & IG48EmpD)](): U8
  fun g(): U8

interface val IG48EmpLarge
  fun f[A: IG48EmpC, B: IG48EmpD, X: (A & B)](): U8
  fun g(): U8

class val IG48EmpR1
  let _s: String = "abc"
  fun f[A: IG48EmpC, B: IG48EmpD, X: U8](): U8 => 0
  fun g(): U8 => _s.size().u8()

class val IG48EmpR2
  let _n: U64 = 8
  fun f[A: IG48EmpC, B: IG48EmpD, X: (A & B)](): U8 => 0
  fun g(): U8 => _n.u8()

class IG49Box[A]

class IG49Cell
  var n: U8 = 7

type IG49Op is ((U8, String) | (None, String) | None)

primitive IG49Show
  fun apply(x: (U8 | None)): String =>
    match \exhaustive\ x
    | let u: U8 => u.string()
    | None => "None"
    end

  fun op(x: IG49Op): String =>
    match \exhaustive\ x
    | (let u: U8, let s: String) => u.string() + s
    | (None, let s: String) => "None" + s
    | None => "None"
    end

primitive IG49Fits
  // The constraint of B says what A is.
  fun local[A: Any val, B: (IG49Box[A] & IG49Box[U8])](a: A): String =>
    let x: U8 = a
    x.string()

  fun argument[A: Any val, B: (IG49Box[A] & IG49Box[U8])](a: A): String =>
    IG49Show(a)

  fun result[A: Any val, B: IG49Box[A]](a: A, other: U8): U8 =>
    iftype B <: IG49Box[U8] then a else other end

  fun as_target[A: Any val, B: (IG49Box[A] & IG49Box[(U8 | None)])](u: U8): A =>
    u

  fun object_written[A, B: (IG49Box[A] & IG49Box[IG49Cell ref])](a: A): U8 =>
    let x: IG49Cell ref = consume a
    x.n = x.n + 1
    x.n

  fun tuple[A: Any val, B: (IG49Box[A] & IG49Box[(U8, U8)])](a: A): String =>
    let x: (((U8 | None), U8) | None) = a
    match x
    | (let p: (U8 | None), let q: U8) => IG49Show(p) + "/" + q.string()
    else
      "none"
    end

  // The literal has a tuple where the target has a union.
  fun tuple_literal[A: Any val, B: (IG49Box[A] & IG49Box[IG49Op])](u: U8): String =>
    let x: ((String, A) | None) = ("x", (u, "s"))
    try
      (_, let y) = x as (String, A)
      IG49Show.op(y)
    else
      "bad"
    end

  fun partial[A: Any val, B: (IG49Box[A] & IG49Box[U8])](a: A): U8 =>
    let p = this~_sum(a)
    p(1)

  fun _sum(x: U8, y: U8): U8 => x + y

  // An A in the literal is a tuple that has another layout in the target.
  fun tuple_in_literal[A: Any val, B: (IG49Box[A] & IG49Box[(U8, String)])](
    a: A)
    : String
  =>
    let x: (IG49Op, U8) = (a, 1)
    IG49Show.op(x._1) + x._2.string()

  // One part fits because of B, and the other one is a U8 or a None.
  fun union[A: Any val, B: (IG49Box[A] & IG49Box[U8])](
    a: (A | None),
    b: (None | A))
    : String
  =>
    let x: (U8 | None) = a
    let y: (None | U8) = b
    IG49Show(x) + "/" + IG49Show(y)

  fun array[A: Any val, B: (IG49Box[A] & IG49Box[U8])](a: A): String =>
    let xs = [as (U8 | None): None; a]
    try IG49Show(xs(0)?) + "/" + IG49Show(xs(1)?) else "bad" end

  fun default[A: Any val, B: (IG49Box[A] & IG49Box[(U8 | None)])](
    a: A = U8(13))
    : String
  =>
    IG49Show(a)

  fun control[A: Any val, B: (IG49Box[A] & IG49Box[U8])](
    a: A,
    c: U8)
    : String
  =>
    let w: (U8 | None) = while true do break a else None end
    let t: (U8 | None) = try if c == 0 then error end; a else None end
    let m: (U8 | None) = match c | 0 => a else None end
    IG49Show(w) + "/" + IG49Show(t) + "/" + IG49Show(m)

  // The type parameters are the same, and only the constraint of K has a type.
  fun to_equal[A: Any val, K: U8, B: (IG49Box[K] & IG49Box[A])](u: U8): A =>
    u

  // No A is a String and a U8.
  fun no_value[A: String](a: A): String =>
    iftype A <: U8 then
      let b: Bool = a
      b.string()
    else
      a
    end

primitive IG49Run
  fun apply(out: _SyncOut) =>
    let name = "value-fits-because-of-another-type-parameter"
    out.push(name, IG49Fits.local[U8, IG49Box[U8]](1))
    out.push(name, IG49Fits.argument[U8, IG49Box[U8]](2))
    out.push(name, IG49Fits.result[U8, IG49Box[U8]](3, 0).string())
    out.push(name, IG49Fits.result[U16, IG49Box[U16]](3, 4).string())
    out.push(name,
      IG49Show(IG49Fits.as_target[(U8 | None), IG49Box[(U8 | None)]](5)))
    out.push(name,
      IG49Fits.object_written[IG49Cell ref, IG49Box[IG49Cell ref]](IG49Cell).string())
    out.push(name, IG49Fits.tuple[(U8, U8), IG49Box[(U8, U8)]]((6, 7)))
    out.push(name, IG49Fits.tuple_literal[IG49Op, IG49Box[IG49Op]](8))
    out.push(name, IG49Fits.partial[U8, IG49Box[U8]](9).string())
    out.push(name, IG49Fits.no_value[String]("text"))
    out.push(name,
      IG49Fits.tuple_in_literal[(U8, String), IG49Box[(U8, String)]]((11, "t")))
    out.push(name, IG49Fits.union[U8, IG49Box[U8]](12, None))
    out.push(name, IG49Fits.union[U8, IG49Box[U8]](None, 12))
    out.push(name, IG49Fits.array[U8, IG49Box[U8]](12))
    out.push(name, IG49Fits.default[(U8 | None), IG49Box[(U8 | None)]]())
    out.push(name, IG49Fits.control[U8, IG49Box[U8]](14, 0))
    out.push(name, IG49Fits.control[U8, IG49Box[U8]](14, 1))
    out.push(name, IG49Fits.to_equal[U8, U8, IG49Box[U8]](15).string())
