trait val IS01Displayable
  fun display(): String

class IS01Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 =>
    0

  fun get(): I32 iftype A <: Stringable val and A <: IS01Displayable =>
    1

primitive IS01Run
  fun apply(out: _SyncOut) =>
    let c = IS01Container[U32](42)
    out.exit("iftype-specialization-and-same-param", c.get())

actor IS02Worker[A: Any val]
  var _result: I32 = 0

  new create() =>
    None

  be run(data: A, cb: {(I32)} val) =>
    _result = 0
    cb(_result)

  be run(data: A, cb: {(I32)} val) iftype A <: Stringable val =>
    _result = 1
    cb(_result)

primitive IS02Run
  fun apply(collector: _Collector) =>
    let w = IS02Worker[U32]
    w.run(42, {(code: I32) =>
      collector.record(0, "iftype-specialization-behavior", code.string())
    })

actor IS03Receiver
  be accept(data: Array[U32] iso, collector: _Collector) =>
    collector.record(1, "iftype-specialization-clone-iso-return", "1")

primitive IS03Run
  fun apply(collector: _Collector) =>
    let arr: Array[U32] val = [1; 2; 3]
    let cloned: Array[U32] iso = arr.clone()
    let receiver = IS03Receiver
    receiver.accept(consume cloned, collector)

class IS04Mutable
  var x: U32

  new create(x': U32) =>
    x = x'

primitive IS04Run
  fun apply(out: _SyncOut) =>
    let arr = Array[IS04Mutable]
    arr.push(IS04Mutable(1))
    let cloned = arr.clone()
    cloned.push(IS04Mutable(2))
    out.exit("iftype-specialization-clone-ref-default", cloned.size().i32())

class val IS05Opaque

class IS05Container[A: Any val, B: Any val]
  var _a: A
  var _b: B

  new create(a: A, b: B) =>
    _a = a
    _b = b

  fun describe(): I32 =>
    0

  fun describe(): I32 iftype A <: Stringable val and B <: Stringable val =>
    1

primitive IS05Run
  fun apply(out: _SyncOut) =>
    let c = IS05Container[U32, IS05Opaque](42, IS05Opaque)
    out.exit("iftype-specialization-conjunction-fallback", c.describe())

class IS06Container[A: Any val, B: Any val]
  var _a: A
  var _b: B

  new create(a: A, b: B) =>
    _a = a
    _b = b

  fun describe(): I32 =>
    0

  fun describe(): I32 iftype A <: Stringable val and B <: Stringable val =>
    1

primitive IS06Run
  fun apply(out: _SyncOut) =>
    let c = IS06Container[U32, U64](42, 99)
    out.exit("iftype-specialization-conjunction-guard", c.describe())

class IS07Container[A: Any val]
  var _data: A
  var _code: I32

  new create(data: A) =>
    _data = data
    _code = 0

  new create(data: A) iftype A <: Stringable val =>
    _data = data
    _code = 1

  fun code(): I32 => _code

primitive IS07Run
  fun apply(out: _SyncOut) =>
    let c = IS07Container[U32](42)
    out.exit("iftype-specialization-constructor", c.code())

class IS08C[A: Any val]
  fun f(): U8 iftype A <: U8 => 1
  fun f(): U8 iftype A <: U16 => 2
  fun f(): U8 iftype A <: U32 => 3
  fun f(): U8 => 4

primitive IS08Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    if IS08C[U8].f() == 1 then r = r + 1 end
    if IS08C[U16].f() == 2 then r = r + 2 end
    if IS08C[U32].f() == 3 then r = r + 4 end
    if IS08C[U64].f() == 4 then r = r + 8 end
    out.exit("iftype-specialization-default-declared-last", r)

trait IS09Hashable
  fun hash(): USize

primitive IS09MyHash is IS09Hashable
  fun hash(): USize => 42

class IS09Container[A: Any val]
  var _a: A

  new create(a: A) =>
    _a = a

  fun describe(): I32 =>
    0

  fun describe(): I32 iftype A <: Stringable val or A <: IS09Hashable val =>
    1

primitive IS09Run
  fun apply(out: _SyncOut) =>
    let c = IS09Container[IS09MyHash](IS09MyHash)
    out.exit("iftype-specialization-disjunction-guard", c.describe())

primitive IS10Checker
  fun check[A: Any val](a: A): U8 =>
    0

  fun check[A: Any val](a: A): U8 iftype A <: U32 val or A <: U8 val =>
    a.string().size().u8()

primitive IS10Run
  fun apply(out: _SyncOut) =>
    let r1 = IS10Checker.check[U32](42)
    let r2 = IS10Checker.check[U8](7)
    let r3 = IS10Checker.check[None](None)
    if (r1 == 2) and (r2 == 1) and (r3 == 0) then
      out.exit("iftype-specialization-disjunction-method-typeparam", 1)
    else
      out.exit("iftype-specialization-disjunction-method-typeparam", 2)
    end

trait val IS11Marker

primitive IS11Tagged is (Stringable & IS11Marker)
  fun string(): String =>
    "tagged"

class IS11Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 =>
    0

  fun get(): I32 iftype A <: Stringable val =>
    1

  fun get(): I32 iftype A <: IS11Marker val =>
    2

primitive IS11Run
  fun apply(out: _SyncOut) =>
    let c = IS11Container[IS11Tagged](IS11Tagged)
    out.exit("iftype-specialization-first-match-wins", c.get())

interface val IS12Named
  fun name_is12(): String

primitive IS12A is IS12Named
  fun name_is12(): String => "A"

trait IS12Constraint
  fun f[X: Any val, Y: X](x: X, y: Y): String => "other"
  fun f[X: Any val, Y: X](x: X, y: Y): String iftype X <: IS12Named =>
    let z: X = y
    x.name_is12() + z.name_is12() + y.name_is12()

trait IS12Nested
  fun f[X: Any val, Y: Array[X] val](y: Y): USize => 0
  fun f[X: Any val, Y: Array[X] val](y: Y): USize iftype X <: U8 => y.size()

trait IS12Default
  fun f[X: Any val, Y: Any val = Array[X] val](): U8 => 0
  fun f[X: Any val, Y: Any val = Array[X] val](): U8 iftype X <: U8 => 1

trait IS12TwoClauses[T: Any val]
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype T <: U8 and X <: U8 => 1

trait IS12Either
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: U8 or X <: U16 => 1

trait IS12OtherConstraint
  fun f[X: Any val, Z: Any val, Y: Array[Z] val](): U8 => 0
  fun f[X: Any val, Z: Any val, Y: Array[Z] val](): U8 iftype X <: U8 => 1

trait IS12Subtrait is IS12Constraint

primitive IS12InheritsConstraint is IS12Subtrait
primitive IS12InheritsNested is IS12Nested
primitive IS12InheritsDefault is IS12Default
primitive IS12InheritsTrueClause is IS12TwoClauses[U8]
primitive IS12InheritsFalseClause is IS12TwoClauses[U16]
primitive IS12InheritsBothClauses[T: Any val] is IS12TwoClauses[T]
primitive IS12InheritsEither is IS12Either
primitive IS12InheritsOtherConstraint is IS12OtherConstraint

primitive IS12OwnUnguarded is IS12Either
  fun f[X: Any val, Y: X](): U8 => 5

primitive IS12Run
  fun apply(out: _SyncOut) =>
    let literal = object is IS12Constraint end

    if
      (IS12InheritsConstraint.f[IS12A, IS12A](IS12A, IS12A) == "AAA") and
      (IS12InheritsConstraint.f[U8, U8](1, 2) == "other") and
      (literal.f[IS12A, IS12A](IS12A, IS12A) == "AAA") and
      (IS12InheritsNested.f[U8, Array[U8] val]([1; 2]) == 2) and
      (IS12InheritsNested.f[U16, Array[U16] val]([1; 2]) == 0) and
      (IS12InheritsDefault.f[U8]() == 1) and
      (IS12InheritsDefault.f[U16]() == 0) and
      (IS12InheritsTrueClause.f[U8, U8]() == 1) and
      (IS12InheritsTrueClause.f[U16, U16]() == 0) and
      (IS12InheritsFalseClause.f[U8, U8]() == 0) and
      (IS12InheritsBothClauses[U8].f[U8, U8]() == 1) and
      (IS12InheritsBothClauses[U16].f[U8, U8]() == 0) and
      (IS12InheritsEither.f[U8, U8]() == 1) and
      (IS12InheritsEither.f[U16, U16]() == 1) and
      (IS12InheritsEither.f[U32, U32]() == 0) and
      (IS12InheritsOtherConstraint.f[U8, U8, Array[U8] val]() == 1) and
      (IS12InheritsOtherConstraint.f[U16, U8, Array[U8] val]() == 0) and
      (IS12OwnUnguarded.f[U8, U8]() == 1) and
      (IS12OwnUnguarded.f[U32, U32]() == 5)
    then
      out.exit("iftype-specialization-inherited-typeparam-constraint", 42)
    end

interface IS13Describable[A: Any val]
  fun describe_is13(): I32

  fun describe_is13(): I32 iftype A <: Stringable val

class IS13Container[A: Any val] is IS13Describable[A]
  var _a: A

  new create(a: A) =>
    _a = a

  fun describe_is13(): I32 =>
    0

  fun describe_is13(): I32 iftype A <: Stringable val =>
    1

primitive IS13Run
  fun apply(out: _SyncOut) =>
    let c: IS13Describable[U32] = IS13Container[U32](42)
    out.exit("iftype-specialization-interface-structural", c.describe_is13())

trait IS14T
  fun f(): U8 => 4

class IS14C[A: Any val] is IS14T
  fun f(): U8 iftype A <: U8 => 1

trait IS14G
  fun g[B: Any val](b: B): U8 => 4

class IS14D is IS14G
  fun g[B: Any val](b: B): U8 iftype B <: U8 => 1

trait IS14P[A: Any val]
  fun h(): U8 => 4

trait IS14Q[A: Any val] is IS14P[A]
  fun h(): U8 iftype A <: U8 => 1

class IS14E[A: Any val] is IS14Q[A]

primitive IS14Run
  fun apply(out: _SyncOut) =>
    var r: I32 = 0
    if IS14C[U8].f() == 1 then r = r + 1 end
    if IS14C[U32].f() == 4 then r = r + 2 end
    if IS14D.g[U8](0) == 1 then r = r + 4 end
    if IS14D.g[U32](0) == 4 then r = r + 8 end
    if IS14E[U8].h() == 1 then r = r + 16 end
    if IS14E[U32].h() == 4 then r = r + 32 end
    out.exit("iftype-specialization-joins-inherited-default", r)

class IS15Container
  new create() => None

  fun apply[A: Any val](a: A): I32 =>
    0

  fun apply[A: Any val](a: A): I32 iftype A <: Stringable val =>
    1

primitive IS15Run
  fun apply(out: _SyncOut) =>
    let c = IS15Container
    out.exit("iftype-specialization-method-typeparam", c[U32](U32(99)))

class IS16Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun apply[B: Any val](b: B): I32 =>
    0

  fun apply[B: Any val](b: B): I32 iftype A <: Stringable val =>
    1

primitive IS16Run
  fun apply(out: _SyncOut) =>
    let c = IS16Container[U32](U32(42))
    out.exit("iftype-specialization-method-typeparam-class-guard", c[U32](U32(99)))

class val IS17NotStringable

class IS17Container
  new create() => None

  fun apply[A: Any val](a: A): I32 =>
    0

  fun apply[A: Any val](a: A): I32 iftype A <: Stringable val =>
    1

primitive IS17Run
  fun apply(out: _SyncOut) =>
    let c = IS17Container
    out.exit("iftype-specialization-method-typeparam-default", c[IS17NotStringable](IS17NotStringable))

primitive IS18Example
  fun check[A: Any val](): I32 => 10
  fun check[B: Any val](): I32 iftype B <: U8 => 30

primitive IS18Run
  fun apply(out: _SyncOut) =>
    out.exit("iftype-specialization-method-typeparam-renamed", IS18Example.check[U8]() + IS18Example.check[U16]())

interface val IS19HasMin
  new val min_value()

primitive IS19Example
  fun check[A: IS19HasMin](): I32 => 10
  fun check[B: IS19HasMin](): I32 iftype B <: U8 =>
    B.min_value().i32() + 42

primitive IS19Run
  fun apply(out: _SyncOut) =>
    out.exit("iftype-specialization-method-typeparam-renamed-body", IS19Example.check[U8]() + IS19Example.check[U16]())

class IS20Pair[A: Any val, B: Any val]
  var _first: A
  var _second: B

  new create(first: A, second: B) =>
    _first = first
    _second = second

  fun code(): I32 =>
    0

  fun code(): I32 iftype (A, B) <: (Stringable val, Stringable val) =>
    3

  fun code(): I32 iftype A <: Stringable val =>
    1

  fun code(): I32 iftype B <: Stringable val =>
    2

primitive IS20Run
  fun apply(out: _SyncOut) =>
    let p = IS20Pair[U32, U32](1, 2)
    out.exit("iftype-specialization-multiple-typeparams", p.code())

class IS21Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 ? =>
    error

  fun get(): I32 iftype A <: Stringable val ? =>
    if _data.string().size() > 100 then error end
    42

primitive IS21Run
  fun apply(out: _SyncOut) =>
    let c = IS21Container[U32](42)
    let r =
      try
        c.get()?
      else
        99
      end
    out.exit("iftype-specialization-partial", r)

primitive IS22P
  fun count[T: Any val](fail: Bool): I32 ? => count[U8](fail)? + 1
  fun count[T: Any val](fail: Bool): I32 iftype T <: U8 ? =>
    if fail then error end
    41

  fun pick[T: Any val](fail: Bool): I32 ? =>
    if fail then error end
    41
  fun pick[T: Any val](fail: Bool): I32 iftype T <: U8 ? =>
    pick[U16](fail)? + 1

primitive IS22Run
  fun apply(out: _SyncOut) =>
    var code: I32 = 0
    try
      if IS22P.count[U16](false)? == 42 then code = code + 1 end
      if IS22P.pick[U8](false)? == 42 then code = code + 1 end
    end
    let count_failed = try IS22P.count[U16](true)?; false else true end
    let pick_failed = try IS22P.pick[U8](true)?; false else true end
    if count_failed and pick_failed then code = code + 1 end
    out.exit("iftype-specialization-partial-calls-across-group", code)

class val IS23NoStringable

class IS23Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 =>
    1

  fun get(): I32 iftype A <: Stringable val =>
    0

primitive IS23Run
  fun apply(out: _SyncOut) =>
    let c = IS23Container[IS23NoStringable](IS23NoStringable)
    out.exit("iftype-specialization-selects-default", c.get())

class IS24Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 =>
    0

  fun get(): I32 iftype A <: Stringable val =>
    1

primitive IS24Run
  fun apply(out: _SyncOut) =>
    let c = IS24Container[U32](42)
    out.exit("iftype-specialization-selects-match", c.get())

trait IS25Base[A: Any val]
  fun describe(): I32 => 0
  fun describe(): I32 iftype A <: Stringable val => 1

trait IS25Middle[A: Any val] is IS25Base[A]

class IS25Impl[A: Any val] is IS25Middle[A]
  var _a: A
  new create(a: A) => _a = a

primitive IS25Run
  fun apply(out: _SyncOut) =>
    let x = IS25Impl[U32](42)
    out.exit("iftype-specialization-trait-chain", x.describe())

trait IS26Describable[A: Any val]
  fun describe(): I32 =>
    0

  fun describe(): I32 iftype A <: Stringable val =>
    1

class IS26Container[A: Any val] is IS26Describable[A]
  var _a: A

  new create(a: A) =>
    _a = a

  fun describe(): I32 =>
    10

  fun describe(): I32 iftype A <: Stringable val =>
    11

primitive IS26Run
  fun apply(out: _SyncOut) =>
    let c = IS26Container[U32](42)
    out.exit("iftype-specialization-trait-override", c.describe())

trait IS27Describable[A: Any val]
  fun describe(): I32 =>
    0

  fun describe(): I32 iftype A <: Stringable val =>
    1

class IS27Container[A: Any val] is IS27Describable[A]
  var _a: A

  new create(a: A) =>
    _a = a

primitive IS27Run
  fun apply(out: _SyncOut) =>
    let c = IS27Container[U32](42)
    out.exit("iftype-specialization-trait-provides", c.describe())

class IS28Pair[A: Any val, B: Any val]
  var _first: A
  var _second: B

  new create(first: A, second: B) =>
    _first = first
    _second = second

  fun code(): I32 =>
    0

  fun code(): I32 iftype (A, B) <: (Stringable val, Stringable val) =>
    1

primitive IS28Run
  fun apply(out: _SyncOut) =>
    let p = IS28Pair[U32, U32](1, 2)
    out.exit("iftype-specialization-tuple-guard", p.code())

class IS29Container[A: Any val]
  var _data: A

  new create(data: A) =>
    _data = data

  fun get(): I32 =>
    0

  fun get(): I32 iftype A <: Stringable val =>
    if _data.string().size() > 0 then 1 else 0 end

primitive IS29Run
  fun apply(out: _SyncOut) =>
    let c = IS29Container[U32](99)
    out.exit("iftype-specialization-type-narrowing", c.get())

// A type argument meets one of the clauses, so an Array[A] is an Array[U8] or
// an Array[U16].
primitive IS30Method
  fun f[A: Any val](a: Array[A]): U8 =>
    0

  fun f[A: Any val](a: Array[A]): U8 iftype A <: U8 or A <: U16 =>
    let pair: ((Array[U8], U8) | (Array[U16], U8)) = (a, 10)
    let array: (Array[U8] | Array[U16]) = a

    let n: U8 =
      match array
      | let x: Array[U8] => 1
      | let x: Array[U16] => 2
      end

    let m: U8 =
      match pair
      | (let x: Array[U8], let y: U8) => y
      | (let x: Array[U16], let y: U8) => y * 2
      end

    let k: U8 =
      match a
      | let x: Array[U8] => 100
      | let x: Array[U16] => 200
      end

    n + m + k

trait val IS30Trait[A: Any val]
  fun f(a: Array[A]): U8 =>
    0

  fun f(a: Array[A]): U8 iftype A <: U8 or A <: U16 =>
    let array: (Array[U8] | Array[U16]) = a

    match array
    | let x: Array[U8] => 1
    | let x: Array[U16] => 2
    end

primitive IS30Inherits[A: Any val] is IS30Trait[A]

primitive IS30Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-specialization-disjunction-type-argument",
      IS30Method.f[U8]([1]).string() + " " +
      IS30Method.f[U16]([1]).string() + " " +
      IS30Method.f[U32]([1]).string() + " " +
      IS30Method.f[(U8 | U16)]([as (U8 | U16): U8(1)]).string() + " " +
      IS30Inherits[U8].f([1]).string() + " " +
      IS30Inherits[U16].f([1]).string() + " " +
      IS30Inherits[U32].f([1]).string())

// The guard compares two type parameters, and one is the constraint of the
// other. In IS31Inherits, one of the two is the type's.
primitive IS31Method
  fun f[X: Any val, Y: X](x: X, y: Y): U8 => 0
  fun f[X: Any val, Y: X](x: X, y: Y): U8 iftype X <: Y =>
    let z: Y = x
    1

trait IS31Trait[X: Any val]
  fun f[Y: X](x: X, y: Y): U8 => 0
  fun f[Y: X](x: X, y: Y): U8 iftype X <: Y =>
    let z: Y = x
    1

primitive IS31Inherits[X: Any val] is IS31Trait[X]

class IS31Foo

// The type argument (IS31Foo trn | IS31Foo val) has (IS31Foo box | IS31Foo val)
// as its alias. A guard needs the exact capability, so that isn't an IS31Foo
// box.
trait IS31AliasTrait
  fun f[X: (IS31Foo trn | IS31Foo val), Y: X!](): U8 => 0
  fun f[X: (IS31Foo trn | IS31Foo val), Y: X!](): U8 iftype X! <: Y => 1

primitive IS31InheritsAlias is IS31AliasTrait

class IS31New
  let n: U8
  new create[X: Any val, Y: X](x: X, y: Y) => n = 0
  new create[X: Any val, Y: X](x: X, y: Y) iftype X <: Y => n = 1

class IS31UnconstrainedNew
  let n: U8
  new create[X](x: X) => n = 0
  new create[X](x: X) iftype X <: U8 => n = 1

actor IS31Behavior
  be f[X: Any val, Y: X](x: X, y: Y, collector: _Collector, slot: USize) =>
    collector.record(slot, "iftype-specialization-dependent-behavior", "0")

  be f[X: Any val, Y: X](x: X, y: Y, collector: _Collector, slot: USize)
    iftype X <: Y
  =>
    collector.record(slot, "iftype-specialization-dependent-behavior", "1")

primitive IS31Run
  fun apply(out: _SyncOut, collector: _Collector) =>
    out.push("iftype-specialization-dependent-method",
      IS31Method.f[U8, U8](1, 2).string() + " " +
      IS31Method.f[(U8 | None), U8](1, 2).string())
    out.push("iftype-specialization-dependent-on-type-parameter-of-type",
      IS31Inherits[U8].f[U8](1, 2).string() + " " +
      IS31Inherits[(U8 | None)].f[U8](1, 2).string())
    out.push("iftype-specialization-dependent-alias",
      IS31InheritsAlias.f[IS31Foo trn, IS31Foo box]().string() + " " +
      IS31InheritsAlias.f[IS31Foo val, IS31Foo val]().string() + " " +
      IS31InheritsAlias.f[(IS31Foo trn | IS31Foo val), IS31Foo box]().string())
    out.push("iftype-specialization-dependent-constructor",
      IS31New.create[U8, U8](1, 2).n.string() + " " +
      IS31New.create[(U8 | None), U8](1, 2).n.string())
    out.push("iftype-specialization-unconstrained-constructor",
      IS31UnconstrainedNew.create[U8](1).n.string() + " " +
      IS31UnconstrainedNew.create[U16](1).n.string())

    let behavior = IS31Behavior
    behavior.f[U8, U8](1, 2, collector, 2)
    behavior.f[(U8 | None), U8](1, 2, collector, 3)

trait IS32Left
  fun f[B: Any val](b: B): (B | String) => "left default"
  fun f[B: Any val](b: B): String iftype B <: U8 => "left U8"

trait IS32Right
  fun f[B: Any val](b: B): (B | String) => "right default"
  fun f[B: Any val](b: B): String iftype B <: U8 => "right U8"

class IS32A is (IS32Left & IS32Right)
  fun f[B: Any val](b: B): (B | String) => "A default"
  fun f[B: Any val](b: B): String iftype B <: U8 => "A U8"

  fun total[B: Any val](b: B): String ? => error
  fun total[B: Any val](b: B): String iftype B <: U8 => "total"

class IS32B
  fun f[B: Any val](b: B): (B | String) => "B default"
  fun f[B: Any val](b: B): String iftype B <: U8 => "B U8"

primitive IS32Constrained[T: (IS32A | IS32B)]
  fun apply(t: T): String => t.f[U8](1)

primitive IS32Recursive
  fun f[B: Any val](b: B, n: U8): B => b

  fun f[B: Any val](b: B, n: U8): B iftype B <: U8 =>
    if n == 0 then return b end
    let rest: U8 = f[B](b, n - 1)
    rest + 1

class IS32Foo
class IS32Cell[T: Any #any]

class IS32This[A: Any #any]
  fun box f(): U8 iftype A <: IS32Cell[this->IS32Foo ref] ref => 1
  fun box f(): (U8 | String) => "box"

// The guard of IS32Ring needs more work than a call can spend on it. So the
// call has the default method's type, but the specialization runs.
primitive IS32Ring
  fun f[A: Any #any](): (U8 | String) => "default"
  fun f[A: Any #any](): U8 iftype A <: IS32J0 ref => 1

class IS32K0
  fun a(): IS32K1 => IS32K1
  fun b(): IS32K0 => IS32K0

interface IS32J0
  fun a(): IS32J0
  fun b(): IS32J1

class IS32K1
  fun a(): IS32K2 => IS32K2
  fun b(): IS32K1 => IS32K1

interface IS32J1
  fun a(): IS32J1
  fun b(): IS32J2

class IS32K2
  fun a(): IS32K3 => IS32K3
  fun b(): IS32K2 => IS32K2

interface IS32J2
  fun a(): IS32J2
  fun b(): IS32J3

class IS32K3
  fun a(): IS32K4 => IS32K4
  fun b(): IS32K3 => IS32K3

interface IS32J3
  fun a(): IS32J3
  fun b(): IS32J4

class IS32K4
  fun a(): IS32K5 => IS32K5
  fun b(): IS32K4 => IS32K4

interface IS32J4
  fun a(): IS32J4
  fun b(): IS32J5

class IS32K5
  fun a(): IS32K6 => IS32K6
  fun b(): IS32K5 => IS32K5

interface IS32J5
  fun a(): IS32J5
  fun b(): IS32J6

class IS32K6
  fun a(): IS32K7 => IS32K7
  fun b(): IS32K6 => IS32K6

interface IS32J6
  fun a(): IS32J6
  fun b(): IS32J7

class IS32K7
  fun a(): IS32K8 => IS32K8
  fun b(): IS32K7 => IS32K7

interface IS32J7
  fun a(): IS32J7
  fun b(): IS32J8

class IS32K8
  fun a(): IS32K9 => IS32K9
  fun b(): IS32K8 => IS32K8

interface IS32J8
  fun a(): IS32J8
  fun b(): IS32J9

class IS32K9
  fun a(): IS32K10 => IS32K10
  fun b(): IS32K9 => IS32K9

interface IS32J9
  fun a(): IS32J9
  fun b(): IS32J10

class IS32K10
  fun a(): IS32K11 => IS32K11
  fun b(): IS32K10 => IS32K10

interface IS32J10
  fun a(): IS32J10
  fun b(): IS32J11

class IS32K11
  fun a(): IS32K12 => IS32K12
  fun b(): IS32K11 => IS32K11

interface IS32J11
  fun a(): IS32J11
  fun b(): IS32J12

class IS32K12
  fun a(): IS32K13 => IS32K13
  fun b(): IS32K12 => IS32K12

interface IS32J12
  fun a(): IS32J12
  fun b(): IS32J13

class IS32K13
  fun a(): IS32K0 => IS32K0
  fun b(): IS32K13 => IS32K13

interface IS32J13
  fun a(): IS32J13
  fun b(): IS32J0

primitive IS32Run
  fun apply(out: _SyncOut) =>
    let a: IS32A ref = IS32A
    let written: String = a.f[U8](1)
    let inferred: String = a.f(U8(1))
    out.push("iftype-specialization-by-method-type-argument",
      written + ", " + inferred + ", " + a.total[U8](1))

    let union: (IS32A | IS32B) = IS32B
    let isect: (IS32Left & IS32Right) = a
    let mixed: ((IS32Left & IS32Right) | IS32B) = a
    let from_union: String = union.f[U8](1)
    let from_isect: String = isect.f[U8](1)
    let from_mixed: String = mixed.f[U8](1)
    out.push("iftype-specialization-by-method-type-argument-of-union",
      from_union + ", " + from_isect + ", " + from_mixed + ", " +
      IS32Constrained[(IS32A | IS32B)](IS32B) + ", " +
      IS32Constrained[IS32A](a))

    out.push("iftype-specialization-recursive",
      IS32Recursive.f[U8](3, 2).string())

    let this_ref: IS32This[IS32Cell[IS32Foo ref] ref] ref =
      IS32This[IS32Cell[IS32Foo ref] ref]
    let this_box: IS32This[IS32Cell[IS32Foo ref] ref] box = this_ref
    let from_ref: U8 = this_ref.f()
    let from_box: (U8 | String) = this_box.f()
    out.push("iftype-specialization-by-this",
      from_ref.string() + ", " + from_box.string())

    // The assignment of a String compiles only if the call has the default
    // method's type.
    var from_ring = IS32Ring.f[IS32K0 ref]()
    out.push("iftype-specialization-over-the-work-limit", from_ring.string())
    from_ring = "wide"

primitive IS33Default[A: Any val]
  fun f(x: I32): I32 =>
    x

  fun f(x: I32 = 1): I32 iftype A <: Stringable val =>
    x

  fun f(x: I32 = 2): I32 iftype A <: Any val =>
    x

  fun eq(that: Any box, x: I32): Bool =>
    x == 0

  fun eq(that: Any box, x: I32 = 1): Bool iftype A <: Stringable val =>
    x == 1

  fun eq(that: Any box, x: I32 = 2): Bool iftype A <: Any val =>
    x == 1

primitive IS33Caller[A: Any val]
  fun call(): I32 =>
    IS33Default[A].f()

  fun partial(): I32 =>
    (IS33Default[A]~f())()

  fun pattern(): I32 =>
    match "any"
    | IS33Default[A] => 1
    else
      2
    end

// A guard is always true, so only the two methods with a default can run.
primitive IS33Run
  fun apply(out: _SyncOut) =>
    out.exit("iftype-specialization-defaults-first",
      (IS33Caller[U8].call() * 100) + (IS33Caller[U8].partial() * 10) +
      IS33Caller[U8].pattern())
    out.exit("iftype-specialization-defaults-second",
      (IS33Caller[IS33Run].call() * 100) +
      (IS33Caller[IS33Run].partial() * 10) + IS33Caller[IS33Run].pattern())

class IS34Foo

class IS34Cell[T: Any #any]

trait IS34T[A: Any #any]
  fun box get(): U8 iftype A <: IS34Cell[this->IS34Foo ref] ref =>
    1

  fun box get(): (U8 | String) =>
    "default"

class IS34C[A: Any #any] is IS34T[A]
  new create() => None

class IS34D[A: Any #any] is IS34T[A]
  new create() => None

class IS34Holder[S: (IS34C[IS34Ref] ref | IS34D[IS34Ref] ref)]
  var _s: S

  new create(s: S) => _s = consume s

  fun ref read(): U8 => _s.get()

type IS34Ref is IS34Cell[IS34Foo ref] ref
type IS34Box is IS34Cell[IS34Foo box] ref

// The guard mentions `this`, whose only possible capability comes from the type
// parameter and not from its constraint's members.
primitive IS34Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-specialization-by-this-of-type-parameter",
      narrowed[IS34C[IS34Ref] ref](IS34C[IS34Ref]).string() + ", " +
      from_union[IS34D[IS34Ref] ref](IS34D[IS34Ref]).string() + ", " +
      aliased[IS34C[IS34Box] trn](recover IS34C[IS34Box] end).string() + ", " +
      from_val[IS34D[IS34Ref] val](recover IS34D[IS34Ref] end).string() +
      ", " + IS34Holder[IS34D[IS34Ref] ref](IS34D[IS34Ref]).read().string())

  fun narrowed[S: IS34C[IS34Ref] #any](s: S): U8 =>
    iftype S <: IS34C[IS34Ref] ref then s.get() else 0 end

  fun from_union[S: (IS34C[IS34Ref] ref | IS34D[IS34Ref] ref)](s: S): U8 =>
    s.get()

  fun aliased[S: (IS34C[IS34Box] trn | IS34D[IS34Box] trn)](s: S!): U8 =>
    s.get()

  fun from_val[S: (IS34C[IS34Ref] val | IS34D[IS34Ref] val)](s: S)
    : (U8 | String)
  =>
    s.get()

trait val IS35Foo
  fun n(): U8

primitive IS35Bar is IS35Foo
  fun n(): U8 => 7

class val IS35Holder[T: IS35Foo]
  let _t: T

  new val create(t: T) => _t = t

  fun get(): U8 => _t.n()

trait IS35Trait
  fun guarded[A: Any val](a: A): U8 => 0

  fun guarded[A: Any val](a: A): U8 iftype A <: IS35Foo =>
    let l: {(IS35Holder[A]): U8} val = {(h: IS35Holder[A]): U8 => h.get()}
    l(IS35Holder[A](a))

primitive IS35Inherits is IS35Trait

class IS35Label

class IS35Person
  let label: IS35Label = IS35Label

// The types in a lambda type need the guard or the iftype around it.
primitive IS35Run
  fun apply(out: _SyncOut) =>
    out.push("iftype-specialization-lambda-type-uses-the-guard",
      IS35Inherits.guarded[IS35Bar](IS35Bar).string() + ", " +
      IS35Inherits.guarded[U8](3).string() + ", " +
      viewed[IS35Person ref](IS35Person).string() + ", " +
      viewed[IS35Person tag](IS35Person).string())

  fun viewed[T: IS35Person #any](t: T): U8 =>
    iftype T <: IS35Person #read then
      let l: {(T->IS35Label): U8} val = {(x) => 5}
      l(t.label)
    else
      0
    end
