interface val IR01Pick[A: Any val]
  fun pick_ir01[X: A, Y: X](y: Y): String iftype X <: String
  fun pick_ir01[X: A, Y: X](y: Y): (Y | String)

interface val IR01Same[A: Any val] is IR01Pick[A]
  fun pick_ir01[X: A, Y: X](y: Y): Y iftype X <: String
  fun pick_ir01[X: A, Y: X](y: Y): (Y | String)

class val IR01Echo[A: Any val]
  new val create() => None
  fun pick_ir01[X: A, Y: X](y: Y): Y iftype X <: String => y
  fun pick_ir01[X: A, Y: X](y: Y): (Y | String) => "default"

primitive IR01Convert
  fun apply[A: Any val](e: IR01Echo[A]): IR01Pick[A] => e

interface val IR01Counter[A: Any val]
  fun number_ir01[X: A, Y: X](y: Y): A iftype X <: (U8 | None)
  fun number_ir01[X: A, Y: X](y: Y): Any val

class val IR01Digit[A: Any val]
  new val create() => None
  fun number_ir01[X: A, Y: X](y: Y): Y iftype X <: (U8 | None) => y
  fun number_ir01[X: A, Y: X](y: Y): Any val => "default"

primitive IR01ToCounter
  fun apply[A: Any val](d: IR01Digit[A]): IR01Counter[A] => d

interface val IR01Limit[A: Any val]
  fun limit_ir01[X: Any val, Y: X](y: Y): A iftype X <: A
  fun limit_ir01[X: Any val, Y: X](y: Y): Any val

class val IR01Bounded[A: Any val]
  new val create() => None
  fun limit_ir01[X: Any val, Y: X](y: Y): Y iftype X <: A => y
  fun limit_ir01[X: Any val, Y: X](y: Y): Any val => "default"

primitive IR01ToLimit
  fun apply[A: Any val](b: IR01Bounded[A]): IR01Limit[A] => b

interface val IR01Chain[A: Any val]
  fun link_ir01[X: A, Y: X](y: Y): IR01Chain[Y] iftype X <: String
  fun link_ir01[X: A, Y: X](y: Y): (IR01Chain[Y] | None)
  fun name_ir01(): String

class val IR01Loop[A: Any val]
  new val create() => None
  fun link_ir01[X: A, Y: X](y: Y): IR01Loop[Y] iftype X <: String => IR01Loop[Y]
  fun link_ir01[X: A, Y: X](y: Y): (IR01Loop[Y] | None) => None
  fun name_ir01(): String => "loop"

trait val IR01Numbered
  fun number_ir01(): U8

interface val IR01Shown
  fun show_ir01[X: Any val, Y: X](y: Y): Stringable val
    iftype X <: Stringable val
  fun show_ir01[X: Any val, Y: X](y: Y): Any val
  fun shown_ir01(): String

class val IR01Mixed
  new val create() => None
  fun show_ir01[X: Any val, Y: X](y: Y): Y iftype Y <: IR01Numbered => y
  fun show_ir01[X: Any val, Y: X](y: Y): (Y | Stringable val) => y
  fun shown_ir01(): String => "mixed"

interface val IR01Tested
  fun test_ir01[X: Any val, Y: X](y: Y): U8
    iftype Y <: IR01Numbered and X <: Stringable val
  fun test_ir01[X: Any val, Y: X](y: Y): Any val
  fun tested_ir01(): String

class val IR01Yes
  new val create() => None
  fun test_ir01[X: Any val, Y: X](y: Y): U8 iftype Y <: Stringable val => 1
  fun test_ir01[X: Any val, Y: X](y: Y): Any val => y
  fun tested_ir01(): String => "yes"

primitive IR01Run
  fun apply(out: _SyncOut) =>
    let case_label = "guard-on-the-bound-of-another-type-parameter"
    let same: IR01Same[(String | U8)] = IR01Echo[(String | U8)]
    out.push(case_label, "override " + same.pick_ir01[String, String]("a"))

    let pick = IR01Convert[(String | U8)](IR01Echo[(String | U8)])
    out.push(case_label, "conversion " + pick.pick_ir01[String, String]("b"))

    match pick.pick_ir01[(String | U8), U8](3)
    | let s: String => out.push(case_label, "other " + s)
    | let n: U8 => out.push(case_label, "number " + n.string())
    end

    let number = IR01ToCounter[U8](IR01Digit[U8])
    let four: Any val = number.number_ir01[U8, U8](4)
    match four
    | let n: U8 => out.push(case_label, "number " + n.string())
    else
      out.push(case_label, "not a number")
    end

    let limit = IR01ToLimit[U8](IR01Bounded[U8])
    let six: Any val = limit.limit_ir01[U8, U8](6)
    match six
    | let n: U8 => out.push(case_label, "limit " + n.string())
    else
      out.push(case_label, "no limit")
    end

    let chain: IR01Chain[String] = IR01Loop[String]
    let linked: (IR01Chain[String] | None) =
      chain.link_ir01[String, String]("c")
    match linked
    | let c: IR01Chain[String] => out.push(case_label, "chain " + c.name_ir01())
    | None => out.push(case_label, "no chain")
    end

    let mixed: Any val = IR01Mixed
    match mixed
    | let s: IR01Shown => out.push(case_label, "shown " + s.shown_ir01())
    else
      out.push(case_label, "not shown")
    end

    let yes: Any val = IR01Yes
    match yes
    | let t: IR01Tested => out.push(case_label, "tested " + t.tested_ir01())
    else
      out.push(case_label, "not tested")
    end

class IR02B
class IR02A
  embed embedded: IR02B
  new create() =>
    if true
    then embedded = IR02B
    else embedded = IR02B
    end

primitive IR02Run
  fun apply(out: _SyncOut) =>
    let case_label = "if-block-ending-with-embed-assign"
    IR02A
    out.exit(case_label, 0)

class IR03C

trait IR03Tr
  fun tagged[A: IR03C #any, B: A](): String => "default"
  fun tagged[A: IR03C #any, B: A](): String
    iftype A! <: IR03C tag and B <: IR03C iso =>
    "iso"

  fun boxed[A: IR03C #any, B: A](): String => "default"
  fun boxed[A: IR03C #any, B: A](): String
    iftype A! <: IR03C box and B <: IR03C trn =>
    "trn"

primitive IR03Inherits is IR03Tr

primitive IR03Declares
  fun tagged[A: IR03C #any, B: A](): String => "default"
  fun tagged[A: IR03C #any, B: A](): String
    iftype A! <: IR03C tag and B <: IR03C iso =>
    "iso"

  fun boxed[A: IR03C #any, B: A](): String => "default"
  fun boxed[A: IR03C #any, B: A](): String
    iftype A! <: IR03C box and B <: IR03C trn =>
    "trn"

primitive IR03Run
  fun apply(out: _SyncOut) =>
    let case_label = "iftype-aliased-subject-inherited-method"
    let results = [
      (IR03Inherits.tagged[IR03C iso, IR03C iso](), "iso")
      (IR03Declares.tagged[IR03C iso, IR03C iso](), "iso")
      (IR03Inherits.boxed[IR03C trn, IR03C trn](), "trn")
      (IR03Declares.boxed[IR03C trn, IR03C trn](), "trn")
      (IR03Inherits.tagged[IR03C ref, IR03C ref](), "default")
      (IR03Declares.tagged[IR03C ref, IR03C ref](), "default")
      (IR03Inherits.boxed[IR03C iso, IR03C iso](), "default")
      (IR03Declares.boxed[IR03C iso, IR03C iso](), "default")
    ]

    var ok = true

    for (i, (result, expected)) in results.pairs() do
      if result != expected then
        out.push(case_label, i.string() + ": " + result + ", expected " +
          expected)
        ok = false
      end
    end

    if ok then out.exit(case_label, 1) end

trait val IR04Bar
trait val IR04Q1
trait val IR04Q2
trait val IR04Q3
  fun three(): String
trait val IR04Q4
trait val IR04Q5
trait val IR04Q6
trait val IR04Q7

trait val IR04All is (
  IR04Bar & IR04Q1 & IR04Q2 & IR04Q3 & IR04Q4 & IR04Q5 & IR04Q6 & IR04Q7)

class val IR04Baz is IR04All
  new val create() => None
  fun three(): String => "three"

trait IR04Shared[A: Any val, B: Any val]
  fun b(): B

  fun with_let(): String =>
    let bb = b()
    iftype A <: IR04Bar val then
      iftype B <: IR04Q1 val then
        let pair = (bb, U8(1))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_var(p: B): String =>
    var bb = b()
    iftype A <: IR04Bar val then
      iftype B <: IR04Q2 val then
        bb = p
        let pair = (bb, U8(2))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_match(): String =>
    let bb = b()
    iftype A <: IR04Bar val then
      iftype B <: IR04Q3 val then
        match bb
        | let q: IR04Q3 val => q.three()
        end
      else
        "no"
      end
    else
      "no"
    end

  fun with_tuple_param(p: (B, U8)): String =>
    iftype A <: IR04Bar val then
      iftype B <: IR04Q4 val then
        let element: Any val = p._1
        p._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_different_args(): String =>
    let bb = b()
    iftype A <: IR04Bar val then
      iftype B <: IR04Q5 val then
        let pair = (bb, U8(5))
        pair._2.string()
      else
        "no"
      end
    else
      "no"
    end

  fun with_capture(x: Any val): String =>
    iftype A <: IR04Bar val then
      iftype B <: IR04Q6 val then
        match x
        | let captured: B => "captured"
        else
          "no"
        end
      else
        "no"
      end
    else
      "no"
    end

  fun with_dontcare(x: Any val): String =>
    iftype A <: IR04Bar val then
      iftype B <: IR04Q7 val then
        match x
        | let _: B => "skipped"
        else
          "no"
        end
      else
        "no"
      end
    else
      "no"
    end

class IR04SameArgs[T: Any val] is IR04Shared[T, T]
  let _t: T
  new create(t: T) => _t = t
  fun b(): T => _t

class IR04DifferentArgs[T: Any val] is IR04Shared[T, IR04All]
  new create() => None
  fun b(): IR04All => IR04Baz

trait IR04ParamMatch[A: Any val, B: Any val]
  fun with_param(p: B): String =>
    iftype A <: Stringable val then
      iftype B <: Stringable val then
        match p
        | let u: U8 => "u8 " + u.string()
        | let s: Stringable val => s.string()
        end
      else
        "no"
      end
    else
      "no"
    end

class IR04ParamMatcher[T: Any val] is IR04ParamMatch[T, T]
  new create() => None

class val IR04Named is Stringable
  new val create() => None
  fun string(): String iso^ => "named".clone()

primitive IR04Run
  fun apply(out: _SyncOut) =>
    let case_label = "iftype-nested-narrowed-local-in-provided-method"
    let traits = IR04SameArgs[IR04All](IR04Baz)
    out.push(
      case_label,
      traits.with_let() + " " + traits.with_var(IR04Baz) + " " +
      traits.with_match() + " " + traits.with_tuple_param((IR04Baz, 4)) + " " +
      IR04DifferentArgs[IR04All].with_different_args())
    out.push(case_label, traits.with_capture(IR04Baz) + " " +
      traits.with_dontcare(IR04Baz))
    let classes = IR04SameArgs[IR04Baz](IR04Baz)
    out.push(
      case_label,
      classes.with_let() + " " + classes.with_var(IR04Baz) + " " +
      classes.with_match() + " " +
      classes.with_tuple_param((IR04Baz, 4)) + " " +
      IR04DifferentArgs[IR04Baz].with_different_args())
    out.push(case_label, classes.with_capture(IR04Baz) + " " +
      classes.with_dontcare(IR04Baz))
    let matcher = IR04ParamMatcher[(U8 | IR04Named)]
    out.push(case_label, matcher.with_param(U8(6)) + " " +
      matcher.with_param(IR04Named))

// An IR05Step is an IR05Guarded, because no type is both an IR05TagG and an
// IR05GivesG. The compiler can't show that, and it can't show the opposite. No
// answer below depends on it.
class IR05TagG
  fun box g_ir05(): String tag => ""
interface IR05HasG
  fun box g_ir05(): Any val
interface IR05GivesG[X: Any val]
  fun box g_ir05(): X
interface IR05Guarded
  fun box m_ir05[M: Any val, G: Any val](): (U8 | String)
  fun box m_ir05[M: Any val, G: Any val](): U8 iftype M <: IR05GivesG[G] val
class IR05Step
  fun box m_ir05[M: Any val, G: Any val](): (U8 | String) => 0
  fun box m_ir05[M: Any val, G: Any val](): (U8 | String)
    iftype M <: IR05TagG val => ""
  fun box m_ir05[M: Any val, G: Any val](): U8 iftype M <: IR05HasG val => 1

interface IR05GuardedByHasG
  fun box m_ir05[M: Any val, G: Any val](): (U8 | String)
  fun box m_ir05[M: Any val, G: Any val](): U8 iftype M <: IR05HasG val

interface IR05GivesU8
  fun box f_ir05[M: IR05Step val](): U8

interface IR05AlwaysGivesU8
  fun box f_ir05[M: Any val](): U8

class IR05StringFirst
  fun box f_ir05[M: Any val](): (U8 | String) => ""
  fun box f_ir05[M: Any val](): String
    iftype M <: (IR05Guarded val | IR05Step val) => ""

class IR05StringLast
  fun box f_ir05[M: Any val](): (U8 | String) => ""
  fun box f_ir05[M: Any val](): String
    iftype M <: (IR05Step val | IR05Guarded val) => ""

class IR05AllStrings[X: Any val]
  fun box f_ir05[M: Any val](): String => "a"
  fun box f_ir05[M: Any val](): String iftype M <: IR05Guarded val => "b"
  fun box f_ir05[M: Any val](): String iftype M <: IR05Step val => "c"

class IR05OrGuard[X: Any val]
  fun box f_ir05[M: Any val](): String => "a"
  fun box f_ir05[M: Any val](): String
    iftype X <: IR05Guarded val or X <: IR05Step val =>
    "b"

class IR05TakesOne
  fun box f_ir05[M: Any val](x: U8): (U8 | String) => ""
  fun box f_ir05[M: Any val](x: U8): U8 iftype M <: IR05Guarded val => 1

primitive IR05Is[A: Any val, B: Any val]
  fun apply(): Bool => false
  fun apply(): Bool iftype A <: B => true

trait IR05T[A, D, P]
  fun f_ir05(): U8 => 3
  fun f_ir05(): U8 iftype D <: None => 1
  fun f_ir05(): U8 iftype A <: P => 2

class IR05K[Y: IR05Step #share, Z: (IR05Guarded val | IR05Step tag),
  B: ((Y | None) & Z),
  A: Any #any, D: Any #any] is IR05T[A, D, IR05Step tag]
  fun f_ir05(): U8 iftype A <: Y => 4

class IR05IsGuarded
  fun box m_ir05[M: Any val, G: Any val](): U8 => 0

trait IR05OneForBoth[A]
  fun g_ir05(): U8 => 0
  fun g_ir05(): U8 iftype A <: IR05Step val and A <: IR05Guarded val => 1

class IR05Inherits[A] is IR05OneForBoth[A]

primitive IR05Run
  fun apply(out: _SyncOut) =>
    let case_label = "iftype-specialization-guard-without-a-proof"
    let checks: Array[(String, Bool)] =
      [ ("string first",
        IR05Is[IR05StringFirst val, IR05GivesU8 val]() == false)
        ("string last", IR05Is[IR05StringLast val, IR05GivesU8 val]() == false)
        ("all strings",
          IR05Is[IR05AllStrings[U8] val, IR05AlwaysGivesU8 val]() == false)
        ("or guard",
          IR05Is[IR05OrGuard[IR05Step val] val,
            IR05AlwaysGivesU8 val]() == false)
        ("takes one", IR05Is[IR05TakesOne val, IR05GivesU8 val]() == false)
        ("own guard in front",
          IR05K[IR05Step val, IR05GuardedByHasG val, IR05Step val, IR05Step val,
            None].f_ir05() == 4)
        ("guard that no type satisfies", IR05Inherits[U8].g_ir05() == 0)
        ("second clause fails", IR05Inherits[IR05IsGuarded val].g_ir05() == 0) ]

    for (name, ok) in checks.values() do
      if not ok then
        out.push(case_label, "wrong method: " + name)
        out.exit(case_label, 1); return
      end
    end
    out.push(case_label, "ok")

interface val IR06Compares
  fun f_ir06[A: Comparable[A] val](a: A): Stringable
  fun f_ir06[A: Comparable[A] val](a: A): U8 iftype A <: U8

primitive IR06ComparesU8
  fun f_ir06[A: Comparable[A] val](a: A): Stringable => "g"
  fun f_ir06[A: Comparable[A] val](a: A): U8 iftype A <: U8 => 5

primitive IR06ComparesNone
  fun f_ir06[A: Comparable[A] val](a: A): Stringable => "c"

primitive IR06ComparesString
  fun f_ir06[A: Comparable[A] val](a: A): Stringable => "c"
  fun f_ir06[A: Comparable[A] val](a: A): String iftype A <: U8 => "s"

interface val IR06Scales
  fun f_ir06[A: (Real[A] val & Number)](a: A): (A | None)
  fun f_ir06[A: (Real[A] val & Number)](a: A): A iftype A <: F64

primitive IR06ScalesF64
  fun f_ir06[A: (Real[A] val & Number)](a: A): (A | None) => None
  fun f_ir06[A: (Real[A] val & Number)](a: A): A iftype A <: F64 => a

primitive IR06ScalesNone
  fun f_ir06[A: (Real[A] val & Number)](a: A): (A | None) => None

interface val IR06ScalesFloat
  fun f_ir06[A: (Real[A] val & Number)](a: A): (A | None)
  fun f_ir06[A: (Real[A] val & Number)](a: A): A iftype A <: Float

interface val IR06Fills
  fun f_ir06[M: Any val, G: Any val](g: G): (U8 | String)
  fun f_ir06[M: Any val, G: Any val](g: G): U8 iftype M <: Array[G] val

primitive IR06FillsNone
  fun f_ir06[M: Any val, G: Any val](g: G): (U8 | String) => "c"

interface val IR06Nests
  fun f_ir06[X: Any val, Y: Any val, Z: Any val](): (U8 | String)
  fun f_ir06[X: Any val, Y: Any val, Z: Any val](): U8
    iftype X <: Array[Y] val and Y <: Array[Z] val and Z <: U8

primitive IR06NestsNone
  fun f_ir06[X: Any val, Y: Any val, Z: Any val](): (U8 | String) => "s"

interface IR06HasOwnHash[K]
  fun own_hash_ir06(): USize
  fun same_ir06(that: box->K!): Bool

interface val IR06Others
  fun f_ir06[A, K: IR06HasOwnHash[K] val, M: Any val](): (U8 | String)
  fun f_ir06[A, K: IR06HasOwnHash[K] val, M: Any val](): U8 iftype M <: U8

primitive IR06OthersNone
  fun f_ir06[A, K: IR06HasOwnHash[K] val, M: Any val](): (U8 | String) => "s"

interface val IR06Named
  fun name_ir06(): String

interface val IR06Sized
  fun size(): USize

interface val IR06Names
  fun f_ir06[A: Any val](a: A): (String | USize)
  fun f_ir06[A: Any val](a: A): String iftype A <: IR06Named

primitive IR06SizeFirst
  fun f_ir06[A: Any val](a: A): (String | USize) => 0
  fun f_ir06[A: Any val](a: A): USize iftype A <: IR06Sized => a.size()
  fun f_ir06[A: Any val](a: A): String iftype A <: IR06Named => a.name_ir06()

interface val IR06SmallText
  fun f_ir06[A: Any val](a: A): (String | U8)
  fun f_ir06[A: Any val](a: A): String iftype A <: (U8 | U16)

primitive IR06LargeNumber
  fun f_ir06[A: Any val](a: A): (String | U8) => 0
  fun f_ir06[A: Any val](a: A): U8 iftype A <: (U16 | U32) => 1
  fun f_ir06[A: Any val](a: A): String iftype A <: (U8 | U16) => "s"

interface val IR06Keeps
  fun f_ir06[A: IR06Named, M: Any val](a: A): Any val
  fun f_ir06[A: IR06Named, M: Any val](a: A): A iftype M <: U8

primitive IR06KeepsNamed
  fun f_ir06[A: IR06Named, M: Any val](a: A): IR06Named => a

interface val IR06Bounded[X: Comparable[X] val]
  fun f_ir06[M: X, N: Any val](): (U8 | String)
  fun f_ir06[M: X, N: Any val](): U8 iftype N <: U8

primitive IR06BoundedNone
  fun f_ir06[M: U8, N: Any val](): (U8 | String) => "s"

interface val IR06Sizes
  fun f_ir06[T: Any val, S: Seq[T] ref](s: S): (USize | None)
  fun f_ir06[T: Any val, S: Seq[T] ref](s: S): USize iftype S <: Array[U16]

primitive IR06SizesNone
  fun f_ir06[T: Any val, S: Seq[T] ref](s: S): (USize | None) => None

interface val IR06HasDefault
  new val create()
  fun name_ir06(): String

interface val IR06UsesDefault
  fun f_ir06[A: Any val, D: IR06HasDefault](): (U8 | String)
  fun f_ir06[A: Any val, D: IR06HasDefault](): U8 iftype A <: U8

primitive IR06UsesDefaultNone
  fun f_ir06[A: Any val, D: IR06HasDefault](): (U8 | String) => D.name_ir06()

interface val IR06Shares
  fun f_ir06[A: Any #share, B: Any val](): (U8 | String)
  fun f_ir06[A: Any #share, B: Any val](): U8 iftype B <: U8

primitive IR06SharesEach
  fun f_ir06[A: Any #share, B: Any val](): U8 iftype A <: Any val => 1
  fun f_ir06[A: Any #share, B: Any val](): U8 iftype A <: Any tag => 2
  fun f_ir06[A: Any #share, B: Any val](): (U8 | String) => "s"

interface IR06Shown is Stringable
  fun shown_ir06(): Bool

interface val IR06KeepsShown
  fun f_ir06[A: IR06Shown ref, M: Any val](a: A): Any
  fun f_ir06[A: IR06Shown ref, M: Any val](a: A): A iftype M <: U8

primitive IR06KeepsShownRef
  fun f_ir06[A: IR06Shown ref, M: Any val](a: A): IR06Shown ref => a

class val IR06Left
class val IR06Right

interface val IR06KeepsMember
  fun f_ir06[
    A: (IR06Left | IR06Right),
    M: Any val
  ](a: A): (IR06Left | IR06Right | None)
  fun f_ir06[A: (IR06Left | IR06Right), M: Any val](a: A): A iftype M <: U8

primitive IR06KeepsUnion
  fun f_ir06[
    A: (IR06Left | IR06Right),
    M: Any val
  ](a: A): (IR06Left | IR06Right) => a

interface val IR06Floats
  fun f_ir06[A: FloatingPoint[A] val, M: Any val](a: A): (A | None)
  fun f_ir06[A: FloatingPoint[A] val, M: Any val](a: A): A iftype M <: U8

primitive IR06FloatsNone
  fun f_ir06[A: FloatingPoint[A] val, M: Any val](a: A): (A | None) => None

class IR06Holds[X]

interface val IR06HoldsAny
  fun f_ir06[A, B](): (U8 | String)
  fun f_ir06[A, B](): U8 iftype A <: IR06Holds[B] ref

primitive IR06HoldsAnyNone
  fun f_ir06[A, B](): (U8 | String) => "s"

interface val IR06Reads
  fun f_ir06[A: IR06Holds[U8] #read, M: Any val](): (U8 | String)
  fun f_ir06[A: IR06Holds[U8] #read, M: Any val](): U8 iftype M <: U8

primitive IR06ReadsVal
  fun f_ir06[A: IR06Holds[U8] #read, M: Any val](): (U8 | String) => "s"
  fun f_ir06[A: IR06Holds[U8] #read, M: Any val](): U8
    iftype A <: IR06Holds[U8] val => 1

type IR06Sixteens is Array[U16] val

interface val IR06SizesNested
  fun f_ir06[T: Any val, S: Seq[Array[T] val] ref](s: S): (USize | None)
  fun f_ir06[T: Any val, S: Seq[Array[T] val] ref](s: S): USize
    iftype S <: Array[IR06Sixteens]

primitive IR06SizesNestedNone
  fun f_ir06[T: Any val, S: Seq[Array[T] val] ref](s: S): (USize | None) => None

type IR06Side is (IR06Left | IR06Right)

interface val IR06KeepsSide
  fun f_ir06[A: IR06Side, M: Any val](a: A): (IR06Left | IR06Right | None)
  fun f_ir06[A: IR06Side, M: Any val](a: A): A iftype M <: U8

primitive IR06KeepsSides
  fun f_ir06[A: IR06Side, M: Any val](a: A): (IR06Left | IR06Right) => a

interface val IR06NamesNamed
  fun f_ir06[A: IR06Named](a: A): (String | USize)
  fun f_ir06[A: IR06Named](a: A): String iftype A <: IR06Sized

primitive IR06NamesAll
  fun f_ir06[A: IR06Named](a: A): (String | USize) => a.name_ir06()

interface val IR06Integers
  fun f_ir06[A: Integer[A] val, M: Any val](): (U8 | String)
  fun f_ir06[A: Integer[A] val, M: Any val](): U8 iftype M <: Array[A] val

primitive IR06IntegersNone
  fun f_ir06[A: Integer[A] val, M: Any val](): (U8 | String) => "s"

interface val IR06KeepsSized
  fun f_ir06[A: (Stringable val & IR06Sized val), M: Any val](a: A): Any val
  fun f_ir06[A: (Stringable val & IR06Sized val), M: Any val](a: A): A
    iftype M <: U8

primitive IR06KeepsSizedVal
  fun f_ir06[A: (Stringable val & IR06Sized val), M: Any val](a: A)
    : (Stringable val & IR06Sized val)
  =>
    a

interface IR06Quiet is InputNotify
  fun quiet_ir06(): Bool

interface val IR06KeepsQuiet
  fun f_ir06[A: IR06Quiet ref, M: Any val](a: A): Any
  fun f_ir06[A: IR06Quiet ref, M: Any val](a: A): A iftype M <: U8

primitive IR06KeepsQuietRef
  fun f_ir06[A: IR06Quiet ref, M: Any val](a: A): IR06Quiet ref => a

interface val IR06Describes
  fun f_ir06[A: IR06Holds[U8] #share](): (String | None)
  fun f_ir06[A: IR06Holds[U8] #share](): None iftype A <: IR06Holds[U8] tag

primitive IR06ByCapability
  fun f_ir06[A: IR06Holds[U8] #share](): (String | None) => None
  fun f_ir06[A: IR06Holds[U8] #share](): String iftype A <: IR06Holds[U8] val =>
    "val"
  fun f_ir06[A: IR06Holds[U8] #share](): None iftype A <: IR06Holds[U8] tag =>
    None

interface val IR06ComparesRef
  fun f_ir06[A: Comparable[A] ref](): (U8 | String)
  fun f_ir06[A: Comparable[A] ref](): U8 iftype A <: Stringable ref

primitive IR06ComparesRefNone
  fun f_ir06[A: Comparable[A] ref](): (U8 | String) => "s"

primitive IR06Is[I: Any val]
  fun guard[A: Any val](): Bool => false
  fun guard[A: Any val](): Bool iftype A <: I => true

  fun condition[A: Any val](): Bool =>
    iftype A <: I then true else false end

  fun value(a: Any val): Bool =>
    match a
    | let _: I => true
    else false
    end

  fun apply[A: Any val](a: A): (Bool | None) =>
    let is_i = guard[A]()
    if (condition[A]() == is_i) and (value(a) == is_i) then is_i end

primitive IR06Run
  fun apply(out: _SyncOut) =>
    let case_label = "iftype-specialization-guards-that-both-hold"
    let compares: IR06Compares = IR06ComparesU8
    let scales: IR06Scales = IR06ScalesF64
    let scaled: (F64 | None) = scales.f_ir06[F64](2)

    let checks = [ as (Bool | None):
      compares.f_ir06[U8](3).string() == "5"
      compares.f_ir06[U16](3).string() == "g"
      match scaled | let r: F64 => r == 2 else false end
    ]
    let subtypes = [ as (Bool | None):
      IR06Is[IR06Compares](IR06ComparesU8)
      IR06Is[IR06Scales](IR06ScalesF64)
      IR06Is[IR06Describes](IR06ByCapability)
    ]
    let others = [ as (Bool | None):
      IR06Is[IR06Compares](IR06ComparesNone)
      IR06Is[IR06Compares](IR06ComparesString)
      IR06Is[IR06Scales](IR06ScalesNone)
      IR06Is[IR06Fills](IR06FillsNone)
      IR06Is[IR06ScalesFloat](IR06ScalesNone)
      IR06Is[IR06Nests](IR06NestsNone)
      IR06Is[IR06Others](IR06OthersNone)
      IR06Is[IR06Names](IR06SizeFirst)
      IR06Is[IR06SmallText](IR06LargeNumber)
      IR06Is[IR06Keeps](IR06KeepsNamed)
      IR06Is[IR06Bounded[U8]](IR06BoundedNone)
      IR06Is[IR06Sizes](IR06SizesNone)
      IR06Is[IR06UsesDefault](IR06UsesDefaultNone)
      IR06Is[IR06Shares](IR06SharesEach)
      IR06Is[IR06KeepsShown](IR06KeepsShownRef)
      IR06Is[IR06KeepsMember](IR06KeepsUnion)
      IR06Is[IR06Floats](IR06FloatsNone)
      IR06Is[IR06HoldsAny](IR06HoldsAnyNone)
      IR06Is[IR06Reads](IR06ReadsVal)
      IR06Is[IR06SizesNested](IR06SizesNestedNone)
      IR06Is[IR06KeepsSide](IR06KeepsSides)
      IR06Is[IR06NamesNamed](IR06NamesAll)
      IR06Is[IR06Integers](IR06IntegersNone)
      IR06Is[IR06KeepsSized](IR06KeepsSizedVal)
      IR06Is[IR06KeepsQuiet](IR06KeepsQuietRef)
      IR06Is[IR06ComparesRef](IR06ComparesRefNone)
    ]

    var code: I32 = 0
    for (i, c) in checks.pairs() do
      if not (match c | let b: Bool => b else false end) then
        code = 1 + i.i32()
      end
    end
    for (i, c) in subtypes.pairs() do
      if not (match c | let b: Bool => b else false end) then
        code = 11 + i.i32()
      end
    end
    for (i, c) in others.pairs() do
      if (match c | let b: Bool => b else true end) then
        code = 21 + i.i32()
      end
    end
    out.exit(case_label, code)

class IR07C

class IR07Read[Z: IR07C #read, A: IR07C #read]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: IR07C val => 2

class IR07Alias[Z: IR07C #send, A: IR07C #send]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: Z! => 2

class IR07Unrelated[Z: IR07C #read, W: IR07C #read, A: IR07C #read]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: Z => 1
  fun f(): U8 iftype A <: W => 2

primitive IR07Run
  fun apply(out: _SyncOut) =>
    let case_label = "iftype-specialization-type-param-capability-set"
    let results = [
      as (String, U8, U8):
      ("read ref val", IR07Read[IR07C ref, IR07C val].f(), 2)
      ("read val val", IR07Read[IR07C val, IR07C val].f(), 1)
      ("read ref box", IR07Read[IR07C ref, IR07C box].f(), 3)
      ("alias iso tag", IR07Alias[IR07C iso, IR07C tag].f(), 2)
      ("alias tag tag", IR07Alias[IR07C tag, IR07C tag].f(), 1)
      ("alias iso val", IR07Alias[IR07C iso, IR07C val].f(), 3)
      ("unrelated ref val val",
        IR07Unrelated[IR07C ref, IR07C val, IR07C val].f(), 2)
      ("unrelated val val val",
        IR07Unrelated[IR07C val, IR07C val, IR07C val].f(), 1)
      ("unrelated ref val box",
        IR07Unrelated[IR07C ref, IR07C val, IR07C box].f(), 3)
    ]

    for (name, got, expected) in results.values() do
      if got != expected then
        out.push(case_label, name + ": got " + got.string() + ", expected " +
          expected.string())
        out.exit(case_label, 1); return
      end
    end
    out.push(case_label, "ok")

struct IR08Holder[X: (U8 | U16)]
  var value: U32
  new create(value': U32) => value = value'

class IR08Named[X: (U8 | U16)]
  let name: String
  new create(name': String) => name = name'

primitive IR08P[A: (U8 | U16 | U32)]
  fun holder[B: (U8 | U16)](): IR08Holder[B] => IR08Holder[B](1)
  fun named[B: (U8 | U16)](): IR08Named[B] => IR08Named[B]("then")

  fun from_let(): U32 =>
    let h: IR08Holder[U8] =
      iftype A <: U8 then holder[A]() else IR08Holder[U8](2) end
    h.value

  fun from_result(): IR08Holder[U8] =>
    iftype A <: U8 then holder[A]() else IR08Holder[U8](2) end

  fun from_argument(): U32 =>
    value_of(iftype A <: U8 then holder[A]() else IR08Holder[U8](2) end)

  fun value_of(h: IR08Holder[U8]): U32 => h.value

  fun from_class(): String =>
    let n: (IR08Named[U8] | None) = iftype A <: U8 then named[A]() end
    match n
    | let n': IR08Named[U8] => n'.name
    | None => "none"
    end

  fun from_tuple(): U32 =>
    (let h: IR08Holder[U8], _) =
      iftype A <: U8 then (holder[A](), 3) else (IR08Holder[U8](2), U8(4)) end
    h.value

  fun apply(out: _SyncOut) =>
    let case_label = "iftype-struct-fits-declared-type"
    out.push(case_label, from_let().string() + " " +
      from_result().value.string() +
      " " + from_argument().string() + " " + from_class() + " " +
      from_tuple().string())

primitive IR08Run
  fun apply(out: _SyncOut) =>
    IR08P[U8](out)
    IR08P[U16](out)
    IR08P[U32](out)

trait val IR09T[P: Any #any, Q: Any #any]
  fun f(t: P, u: Q): (I32, (Q | None)) => (1, None)
  fun f(t: P, u: Q): (I32, (Q | None)) iftype P <: U8 => (2, u)
  fun f(t: P, u: Q): (I32, (Q | None)) iftype Q <: U16 => (3, u)

  fun g[X: P](t: X, u: Q): (I32, (Q | None)) => (4, None)
  fun g[X: P](t: X, u: Q): (I32, (Q | None)) iftype P <: Any val => (5, u)

primitive IR09C[P: Any #any] is IR09T[P, P]

primitive IR09D[P: Any #any] is IR09T[P, Array[P] ref]

trait val IR09V[P: Any #any]
  fun v(): IR09T[P, P] => object val is IR09T[P, P] end

primitive IR09E[P: Any #any] is IR09V[P]

class IR09R

primitive IR09Run
  fun apply(out: _SyncOut) =>
    let case_label = "inherited-iftype-specialization-same-type-param-twice"
    let array = Array[U8]
    var code: I32 = 0

    code = code + check(IR09C[U8].f(1, 7), 2, U8(7), 1)
    code = code + check(IR09C[U16].f(1, 7), 3, U16(7), 2)
    code = code + check(IR09C[U32].f(1, 7), 1, None, 4)
    code = code + check(IR09C[String].g[String]("a", "b"), 5, "b", 8)
    code = code + check(IR09C[IR09R].g[IR09R](IR09R, IR09R), 4, None, 16)
    code = code + check(IR09D[U8].f(1, array), 2, array, 32)
    code = code + check(IR09E[U16].v().f(1, 7), 3, U16(7), 64)
    out.exit(case_label, code)

  fun check(result: (I32, Any), body: I32, value: Any, bit: I32): I32 =>
    if (result._1 == body) and (result._2 is value) then bit else 0 end

class IR10Cell[X: Any val]
  var v: X
  new create(v': X) => v = v'

interface val IR10Made
  new val create()
  fun get_ir10(): U8

trait val IR10B

class val IR10Wrap[T: Any val] is IR10B
  new val create() => None
  fun get_ir10(): U8 => 1

trait IR10Construct[X: IR10Made]
  fun construct(): U8 =>
    iftype X <: IR10B then X.create().get_ir10() else 0 end

class IR10ConstructWrap[T: Any val] is IR10Construct[IR10Wrap[T]]
  new create() => None

trait IR10Narrow[X: Any val, Y: Any val]
  fun through_cell(p: X): X =>
    iftype X <: Stringable val then IR10Cell[X](p).v else p end

  fun read_cell(c: IR10Cell[X] box): X =>
    iftype X <: Stringable val then c.v else c.v end

  fun local(p: X): X =>
    iftype X <: Any val then
      let y: X = IR10Cell[X](p).v
      y
    else
      p
    end

  fun call(p: X): String =>
    iftype X <: Stringable val then p.string() else "no" end

  fun add(p: X): U64 =>
    iftype X <: U64 then (p + IR10Cell[X](p).v) + (p * 2) else 0 end

  fun both(p: X, q: Y): U64 =>
    iftype X <: Stringable val then
      iftype Y <: U64 then
        let same = (digestof IR10Cell[X](p).v) == (digestof q)
        IR10Cell[Y](q).v + if same then 1 else 0 end
      else
        0
      end
    else
      0
    end

class IR10NarrowOne[T: Any val] is IR10Narrow[T, T]
  new create() => None

trait IR10Tuple[X: Any val]
  fun tuple(p: X): X =>
    iftype X <: Any val then
      let y: X = IR10Cell[X](p).v
      y
    else
      p
    end

class IR10TupleOf[T: Any val] is IR10Tuple[(T, U64)]
  new create() => None

trait IR10AnyCap[X: Any #any, Y: Any #any]
  fun same(p: X): Bool =>
    iftype X <: Any val then p is p else false end

  fun same_iso(p: X): Bool =>
    iftype X <: Any iso then p is p else false end

  fun same_alias(p: X): Bool =>
    iftype X! <: Any tag then p is p else false end

  fun same_ephemeral(p: X): Bool =>
    iftype X^ <: Any iso^ then p is p else false end

class IR10AnyCapOne[T: Any #any] is IR10AnyCap[T, T]
  new create() => None

class IR10AnyCapTuple[T: Any val] is IR10AnyCap[(T, U64), U8]
  new create() => None

trait IR10ReadCap[X: Stringable #read, Y: Stringable #read]
  fun call(p: X): String =>
    iftype X <: Stringable val then p.string() else "no" end

class IR10ReadCapOne[T: Stringable #read] is IR10ReadCap[T, T]
  new create() => None

trait IR10ConstructAny[X: IR10Made #any]
  fun construct(): U8 =>
    iftype X <: IR10B then X.create().get_ir10() else 0 end

class IR10ConstructAnyWrap[T: Any val] is IR10ConstructAny[IR10Wrap[T]]
  new create() => None

trait IR10Repeat[X: Any val, Y: Any val]
  fun number(p: X, first: Bool): (X | U64) =>
    iftype X <: Stringable val then
      if first then p else U64(3) end
    else
      U64(0)
    end

  fun tuple(p: X, first: Bool): Bool =>
    iftype X <: Any val then
      let r = if first then p else (U64(3), "z") end
      IR10Cell[(X | (U64, String))](r).v is r
    else
      false
    end

class IR10RepeatOne[T: Any val] is IR10Repeat[T, T]
  new create() => None

class val IR10Plain
  new val create() => None

primitive IR10Run
  fun apply(out: _SyncOut) =>
    let case_label = "inherited-iftype-type-argument-representation"
    let n = IR10NarrowOne[U64]
    let s = IR10NarrowOne[String]
    let t = IR10NarrowOne[(U64, String)]
    (let t1, let t2) = t.local((7, "x"))
    (let u1, let u2) = IR10TupleOf[String].tuple(("x", 7))

    let checks = [
      IR10ConstructWrap[U8].construct() == 1
      n.through_cell(7) == 7
      n.read_cell(IR10Cell[U64](7)) == 7
      n.local(7) == 7
      n.call(7) == "7"
      n.add(7) == 28
      n.both(7, 7) == 8
      s.through_cell("x") == "x"
      s.read_cell(IR10Cell[String]("x")) == "x"
      s.call("x") == "x"
      s.add("x") == 0
      IR10NarrowOne[IR10Plain].call(IR10Plain) == "no"
      t1 == 7
      t2 == "x"
      u1 == "x"
      u2 == 7
      IR10AnyCapOne[U64].same(7)
      IR10AnyCapTuple[String].same(("a", 7))
      IR10AnyCapOne[(IR10Cell[U8] iso, IR10Cell[U8] iso)].same_iso(
        (recover IR10Cell[U8](1) end, recover IR10Cell[U8](2) end))
      IR10AnyCapOne[(IR10Cell[U8] iso, IR10Cell[U8] iso)].same_alias(
        (recover IR10Cell[U8](1) end, recover IR10Cell[U8](2) end))
      IR10AnyCapOne[(IR10Cell[U8] iso, IR10Cell[U8] iso)].same_ephemeral(
        (recover IR10Cell[U8](1) end, recover IR10Cell[U8](2) end))
      IR10ReadCapOne[U64].call(7) == "7"
      IR10ConstructAnyWrap[U8].construct() == 1
      IR10RepeatOne[U64].number(7, true) == 7
      IR10RepeatOne[U64].number(7, false) == 3
      IR10RepeatOne[(U64, String)].tuple((7, "q"), true)
      IR10RepeatOne[(U64, String)].tuple((7, "q"), false)
    ]
    var code: I32 = 1
    for (i, ok) in checks.pairs() do
      if not ok then
        code = i.i32() + 2
        break
      end
    end
    out.exit(case_label, code)

primitive _IR11IsU8
  fun apply[Z: Any val](): U32 => iftype Z <: U8 then 1 else 2 end

trait val _IR11Body[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](): U32 => 0
  fun f[X: P, Y: X](): U32 iftype Z <: U8 and X <: P and Q <: X =>
    _IR11IsU8[Z]()

trait val _IR11BodyN[P: Any #any] is _IR11Body[P, P, U8]
  fun f[X: P, Y: X](): U32 => 3

primitive _IR11BodyC is _IR11BodyN[String]

trait val _IR11Call[P: Any val]
  fun f[X: P](n: U32): U32 => 0
  fun f[X: P](n: U32): U32 iftype P <: U8 and X <: U8 => n + 1

trait val _IR11CallN[P: Any val] is _IR11Call[P]

primitive _IR11CallC is _IR11CallN[U8]

trait val _IR11Default[P: Any #any, Q: Any #any, Z: Any val]
  fun f[X: P, Y: X](n: U32 = _IR11IsU8[Z]()): U32 => 0
  fun f[X: P, Y: X](n: U32 = _IR11IsU8[Z]()): U32 iftype X <: P and Q <: X => n

trait val _IR11DefaultN[P: Any #any, Z: Any val] is _IR11Default[P, P, Z]

primitive _IR11DefaultU8 is _IR11DefaultN[String, U8]
primitive _IR11DefaultU16 is _IR11DefaultN[String, U16]

class _IR11C
  new create() => None

trait _IR11TwoBodiesA[P, Q]
  fun f(x: Any val = U32(5)): U32 => 0
  fun f(x: Any val = U32(5)): U32 iftype Q <: P => 1
  fun f(x: Any val = U32(5)): U32 iftype P <: Q => 2

trait _IR11TwoBodiesB[P, Q]
  fun f(x: Any val = U32(5)): U32
  fun f(x: Any val = U32(5)): U32 iftype Q <: P => 11
  fun f(x: Any val = U32(5)): U32 iftype P <: Q => 12

trait _IR11TwoBodies[P, Q] is (_IR11TwoBodiesA[P, Q] & _IR11TwoBodiesB[P, Q])

trait _IR11TwoBodiesD[Z: _IR11C #read, Y: Z] is _IR11TwoBodies[Y, Z]

class _IR11TwoBodiesC is _IR11TwoBodiesD[_IR11C ref, _IR11C ref]
  new create() => None
  fun f(x: Any val = U32(5)): U32 =>
    match x
    | let n: U32 => n
    else
      0
    end

primitive _IR11CallTwoBodies
  fun default_argument[Z: _IR11C #read, Y: Z](d: _IR11TwoBodiesD[Z, Y]): U32 =>
    d.f()
  fun argument[Z: _IR11C #read, Y: Z](d: _IR11TwoBodiesD[Z, Y]): U32 =>
    d.f(None)

primitive IR11Run
  fun apply(out: _SyncOut) =>
    let case_label = "inherited-specialization-through-trait-between"
    let call: _IR11CallN[U8] = _IR11CallC
    out.push(case_label, "body " + _IR11BodyC.f[String, String]().string())
    out.push(case_label, "call " + call.f[U8](3).string())
    out.push(case_label, "default U8 " +
      _IR11DefaultU8.f[String, String]().string())
    out.push(case_label, "default U16 " +
      _IR11DefaultU16.f[String, String]().string())
    out.push(case_label, "two bodies default " +
      _IR11CallTwoBodies.default_argument[_IR11C ref,
        _IR11C ref](_IR11TwoBodiesC).string())
    out.push(case_label, "two bodies " +
      _IR11CallTwoBodies.argument[_IR11C ref,
        _IR11C ref](_IR11TwoBodiesC).string())

primitive IR12P1
class IR12W[X]

interface IR12I
  fun f_ir12(): IR12I
  fun o_ir12(): U32

interface IR12J
  fun p_ir12(): U32

interface IR12I2
  fun f_ir12(): IR12I
  fun p_ir12(): U32

trait IR12A
  fun f_ir12(): IR12A
  fun o_ir12(): U32

trait IR12T[X] is IR12A
  fun f_ir12(): (IR12T[IR12W[X]] & IR12J)
  fun o_ir12(): U32

class IR12Q[X] is IR12T[X]
  let _n: U32
  new create(n: U32) => _n = n
  fun f_ir12(): (IR12T[IR12W[X]] & IR12J) => IR12Q[IR12W[X]](_n + 1)
  fun o_ir12(): U32 => _n
  fun p_ir12(): U32 => _n * 2

primitive IR12Run
  fun apply(out: _SyncOut) =>
    let case_label = "reach-intersection-subtype-past-divergence-guard"
    (let o, let p, let p2) = call[IR12Q[IR12P1]](IR12Q[IR12P1](7))

    if (o == 7) and (p == 14) and (p2 == 14) then
      out.exit(case_label, 1)
    else
      out.push(case_label, o.string() + " " + p.string() + " " + p2.string())
    end

  fun call[B: (IR12A & IR12J)](b: B): (U32, U32, U32) =>
    let x: (IR12I box & IR12J box) = b
    let y: (IR12I2 box & IR12J box) = b
    (x.o_ir12(), x.p_ir12(), y.p_ir12())

primitive IR13P1
class IR13W[X]

interface IR13I
  fun f_ir13(): IR13I
  fun o_ir13(): U32

trait IR13A
  fun f_ir13(): IR13A
  fun o_ir13(): U32

class IR13Q[X] is IR13A
  let _n: U32
  new create(n: U32) => _n = n
  fun f_ir13(): IR13Q[IR13W[X]] => IR13Q[IR13W[X]](_n + 1)
  fun o_ir13(): U32 => _n

primitive IR13Run
  fun apply(out: _SyncOut) =>
    let case_label = "reach-subtype-past-divergence-guard"
    let a: IR13A = IR13Q[IR13P1](7)
    let i: IR13I = a
    let any: Any ref = IR13Q[IR13P1](8)
    let matched =
      match any
      | let j: IR13I => j.o_ir13()
      else 0
      end

    if (i.o_ir13() == 7) and (matched == 8) then
      out.exit(case_label, 1)
    else
      out.push(case_label, "o=" + i.o_ir13().string() + " matched=" +
        matched.string())
    end

primitive IR14P1
class IR14W[X]

interface IR14I
  fun f_ir14(): IR14I
  fun o_ir14(): U32

interface IR14J
  fun z_ir14(): None
  fun o_ir14(): U32

trait IR14A
  fun f_ir14(): IR14A
  fun o_ir14(): U32

class IR14Q[X] is IR14A
  let _n: U32
  new create(n: U32) => _n = n
  fun f_ir14(): IR14Q[IR14W[X]] => IR14Q[IR14W[X]](_n + 1)
  fun o_ir14(): U32 => _n

class IR14K
  fun z_ir14(): None => None
  fun o_ir14(): U32 => 99

primitive IR14Run
  fun apply(out: _SyncOut) =>
    let case_label = "reach-union-subtype-past-divergence-guard"
    let a: IR14A = IR14Q[IR14P1](7)
    let x: (IR14I | IR14J) = a
    let k: (IR14I | IR14J) = IR14K

    if (x.o_ir14() == 7) and (k.o_ir14() == 99) then
      out.exit(case_label, 1)
    else
      out.push(case_label, "x=" + x.o_ir14().string() + " k=" +
        k.o_ir14().string())
    end

class _IR15Arrays
  embed empty: Array[U32] = []
  embed frozen: Array[U32] val = recover val [as U32: 7; 11] end
  embed grouped: Array[U32]
  embed nested: Array[Array[U32]]
  let left: U32
  let right: U32

  new create(seed: U32) =>
    ((grouped)) = Array[U32].init(seed, 1)
    ((left, (right, (nested)))) =
      ((U32(43), (U32(47), [[as U32: seed; seed + 1]; [as U32: seed + 2]])))

primitive _IR15First
primitive _IR15Second

class _IR15Conditional[T: Any #read]
  embed items: Array[U32]
  embed matched: Array[U32]
  let marker: U32

  new create(seed: U32, fail: Bool) ? =>
    ((items, marker)) =
      if fail then
        error
      else
        iftype T <: U32 then
          ([as U32: seed], U32(17))
        else
          (Array[U32].init(11, 1), U32(19))
        end
      end

    matched = match \exhaustive\ (
      if seed == 0 then _IR15First else _IR15Second end)
    | _IR15First => [as U32: 23]
    | _IR15Second => Array[U32].init(29, 1)
    end

primitive IR15Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "regression-4178"
    let seed = env.args.size().u32()
    let arrays = _IR15Arrays(seed)

    if arrays.empty.size() != 0 then out.exit(case_label, 1); return end
    if arrays.frozen.size() != 2 then out.exit(case_label, 2); return end
    if arrays.nested.size() != 2 then out.exit(case_label, 3); return end
    if (arrays.left != 43) or (arrays.right != 47) then
      out.exit(case_label, 4)
      return
    end

    try
      if (arrays.frozen(0)? != 7) or (arrays.frozen(1)? != 11) then
        out.exit(case_label, 5)
        return
      end

      let first = arrays.nested(0)?
      let second = arrays.nested(1)?
      if (first.size() != 2) or (second.size() != 1) then
        out.exit(case_label, 6)
        return
      end

      if (first(0)? != seed) or (first(1)? != (seed + 1)) or
        (second(0)? != (seed + 2))
      then
        out.exit(case_label, 7)
        return
      end

      if arrays.grouped(0)? != seed then
        out.exit(case_label, 9)
        return
      end

      let literal = _IR15Conditional[U32](seed, false)?
      let constructor = _IR15Conditional[U64](0, false)?
      if (literal.items(0)? != seed) or (literal.marker != 17) or
        (constructor.items(0)? != 11) or (constructor.marker != 19)
      then
        out.exit(case_label, 10)
        return
      end

      try
        _IR15Conditional[U32](seed, true)?
        out.exit(case_label, 11)
        return
      end

      if (literal.matched(0)? != 29) or (constructor.matched(0)? != 23) then
        out.exit(case_label, 12); return
      end
    else
      out.exit(case_label, 8); return
    end
    out.push(case_label, "ok")

class _IR16Arrays
  embed from_if: Array[U32]
  embed from_while: Array[U32]
  embed from_repeat: Array[U32]
  embed from_bare_break: Array[U32] =
    repeat break until true else [as U32: 7] end

  new create(seed: U32, run_while: Bool, use_break: Bool) =>
    from_if = if use_break then [as U32: seed] else [as U32: seed + 1] end

    var remaining: U32 = if run_while then 2 else 0 end
    from_while = while remaining > 0 do
      remaining = remaining - 1
      if use_break then break [as U32: seed] end
      if remaining == 0 then break [as U32: seed + 1] end
      continue
    else
      Array[U32].init(seed + 2, 1)
    end

    from_repeat = repeat
      if use_break then break [as U32: seed + 3] end
      if run_while then continue end
      break [as U32: seed + 5]
    until true else
      [as U32: seed + 4]
    end

class _IR16NestedLoops
  embed outer: Array[U32]
  let inner: U32

  new create(seed: U32) =>
    var saved: Array[U32] = []
    var pending = true
    outer = while pending do
      pending = false
      saved = while true do break [as U32: seed + 1] else [] end
      while pending do
        None
      else
        break (if seed == 0 then break [as U32: 1] else [as U32: seed] end)
      end
      break [as U32: seed + 2]
    else
      []
    end
    inner = try saved(0)? else 0 end

primitive IR16Run
  fun apply(env: Env, out: _SyncOut) =>
    let case_label = "regression-4178-loop"
    let seed = env.args.size().u32()
    let from_break = _IR16Arrays(seed, true, true)
    let from_body = _IR16Arrays(seed, true, false)
    let from_else = _IR16Arrays(seed, false, false)
    let nested = _IR16NestedLoops(seed)
    let nested_operand = _IR16NestedLoops(0)

    try
      if from_break.from_while(0)? != seed then
        out.exit(case_label, 1)
        return
      end
      if from_body.from_while(0)? != (seed + 1) then
        out.exit(case_label, 2)
        return
      end
      if from_else.from_while(0)? != (seed + 2) then
        out.exit(case_label, 3)
        return
      end
      if from_break.from_repeat(0)? != (seed + 3) then
        out.exit(case_label, 4)
        return
      end
      if from_body.from_repeat(0)? != (seed + 4) then
        out.exit(case_label, 5)
        return
      end
      if from_break.from_if(0)? != seed then out.exit(case_label, 6); return end
      if from_body.from_if(0)? != (seed + 1) then
        out.exit(case_label, 7)
        return
      end
      if nested.outer(0)? != seed then out.exit(case_label, 8); return end
      if nested_operand.outer(0)? != 1 then out.exit(case_label, 9); return end
      if nested.inner != (seed + 1) then out.exit(case_label, 10); return end
      if from_else.from_repeat(0)? != (seed + 5) then
        out.exit(case_label, 11)
        return
      end
      if from_break.from_bare_break(0)? != 7 then
        out.exit(case_label, 12)
        return
      end
    else
      out.exit(case_label, 13); return
    end
    out.push(case_label, "ok")

primitive IR17Run
  fun apply(out: _SyncOut) =>
    let a: F64 = 2.2250738585072014e-308
    let ok = a.bits() == 0x0010000000000000
    out.exit("regression-5329", I32(if ok then 1 else 0 end))

primitive IR18P
  fun continue_in_body(): (U32 | None) =>
    var first = true
    repeat
      if first then
        first = false
        continue
      end
      U32(1)
    until true end

  fun continue_in_condition(): (U32 | None) =>
    var first = true
    repeat
      U32(1)
    until
      if first then
        first = false
        continue
      end
      true
    end

  fun break_in_body(): (U32 | None) =>
    repeat
      if true then break end
      U32(1)
    until true end

  fun break_in_condition(): (U32 | None) =>
    repeat
      U32(1)
    until
      if true then break end
      true
    end

  fun break_in_nested_else(): (U32 | None) =>
    repeat
      while false do None else break end
      U32(1)
    until true end

  fun break_in_lambda_capture(): (U32 | None) =>
    repeat
      let f = {()(x: U32 = (if true then break end; U32(2))): U32 => x}
      f()
    until true end

  fun continue_in_then(): (U32 | None) =>
    var first = true
    repeat
      try
        if first then error end
        U32(1)
      else
        U32(3)
      then
        if first then
          first = false
          continue
        end
      end
    until true end

  fun break_in_object_field(): (U32 | None) =>
    repeat
      let o = object
        let x: U32 = (if true then break end; U32(2))
      end
      o.x
    until true end

primitive IR18Run
  fun apply(out: _SyncOut) =>
    let case_label = "repeat-without-else-reached"
    let results: Array[(U32 | None)] val = [
      IR18P.continue_in_body()
      IR18P.continue_in_condition()
      IR18P.break_in_body()
      IR18P.break_in_condition()
      IR18P.break_in_nested_else()
      IR18P.break_in_lambda_capture()
      IR18P.continue_in_then()
      IR18P.break_in_object_field()
    ]

    var nones: USize = 0
    for r in results.values() do
      if r is None then nones = nones + 1 end
    end

    if nones == results.size() then
      out.exit(case_label, 1)
    else
      out.push(case_label, "nones: " + nones.string())
    end

trait IR19T
  fun f(): U32 =>
    repeat U32(3) until true end

class IR19C is IR19T

primitive IR19G
  fun g[A: Any val](a: A): A =>
    repeat a until true end

primitive IR19P
  fun f(): U32 =>
    repeat U32(1) until true end

  fun g(c: Bool): U32 =>
    repeat
      if c then break U32(2) end
      U32(5)
    until true end

primitive IR19Run
  fun apply(out: _SyncOut) =>
    let case_label = "repeat-without-else-type"
    let result: String val =
      IR19P.f().string() + IR19P.g(true).string() + IR19P.g(false).string() +
        IR19C.f().string() + IR19G.g[U32](4).string()

    if result == "12534" then
      out.exit(case_label, 1)
    else
      out.push(case_label, result)
    end

primitive IR20P1
class IR20W[X]

interface IR20I
  fun f_ir20(): IR20I
  fun o_ir20(): U32

trait IR20A
  fun f_ir20(): IR20A
  fun o_ir20(): U32

class IR20Q[X] is IR20A
  let _n: U32
  new create(n: U32) => _n = n
  fun f_ir20(): IR20Q[IR20W[X]] => IR20Q[IR20W[X]](_n + 1)
  fun o_ir20(): U32 => _n

primitive IR20M
  fun constrained[T: IR20I](t: T): U32 =>
    t.o_ir20()

  fun narrowed[T](t: T): String =>
    iftype T <: IR20I then "y" else "n" end

  fun specialized[T: Any ref](): String iftype T <: IR20I =>
    "y"

  fun specialized[T: Any ref](): String =>
    "n"

  fun matched[T: Any ref](t: T): String =>
    match t
    | let i: IR20I => "y"
    else
      "n"
    end

primitive IR20Run
  fun apply(out: _SyncOut) =>
    let case_label = "subtype-past-divergence-guard-through-provides"
    let q = IR20Q[IR20P1](7)
    let i: IR20I = q
    let result: String val =
      i.o_ir20().string() + IR20M.constrained[IR20Q[IR20P1]](q).string() +
        IR20M.narrowed[IR20Q[IR20P1]](q) + IR20M.specialized[IR20Q[IR20P1]]() +
          IR20M.matched[IR20Q[IR20P1]](q) +
        (if q is i then "y" else "n" end)

    if result == "77yyyy" then
      out.exit(case_label, 1)
    else
      out.push(case_label, result)
    end

class IR21N0
class IR21N1
class IR21N2
class IR21N3
class IR21N4
class IR21N5
class IR21N6
class IR21N7
type IR21E0 is (IR21N0 | IR21N1 | Array[IR21E0] | Array[IR21E1])
type IR21E1 is (IR21N2 | IR21N3 | Array[IR21E1] | Array[IR21E2])
type IR21E2 is (IR21N4 | IR21N5 | Array[IR21E2] | Array[IR21E3])
type IR21E3 is (IR21N6 | IR21N7 | Array[IR21E3] | Array[IR21E0])

type IR21Deep is Array[Array[Array[Array[Array[Array[U8]]]]]]
type IR21OtherDeep is Array[Array[Array[Array[Array[Array[U16]]]]]]
type IR21Recursive is Array[Array[Array[IR21E0]]]
type IR21Union is Array[Array[Array[Array[Array[(IR21N0 | IR21N1)]]]]]
type IR21Swapped is Array[Array[Array[Array[Array[(IR21N1 | IR21N0)]]]]]

trait IR21Named[T]
  fun name(): String

class IR21Box[T] is IR21Named[T]
  let _name: String

  new create(name': String) =>
    _name = name'

  fun name(): String => _name

class IR21Holder[T]
  var _box: IR21Box[T]

  new create(box': IR21Box[T]) =>
    _box = box'

  fun ref swap(box': IR21Box[T]): IR21Box[T] => _box = box'

primitive IR21Run
  fun apply(out: _SyncOut) =>
    let case_label = "type-arguments-nested-deeply-or-recursive"
    let deep: IR21Deep = Array[Array[Array[Array[Array[Array[U8]]]]]]
    deep.push(Array[Array[Array[Array[Array[U8]]]]])
    out.push(case_label, deep.size().string())

    out.push(case_label, swap_name[IR21Deep]("deep"))
    out.push(case_label, swap_name[IR21Recursive]("recursive"))
    out.push(case_label, trait_name(IR21Box[IR21Deep]("deep trait")))
    out.push(case_label,
      recursive_trait_name(IR21Box[IR21Recursive]("recursive trait")))

    out.push(case_label, which(IR21Box[IR21Deep]("")))
    out.push(case_label, which(IR21Box[IR21OtherDeep]("")))
    out.push(case_label, which(IR21Box[IR21Recursive]("")))
    out.push(case_label, which(IR21Box[IR21Swapped]("")))
    out.push(case_label, which(IR21Box[U8]("")))

  fun swap_name[T](name: String): String =>
    IR21Holder[T](IR21Box[T](name)).swap(IR21Box[T]("new")).name()

  fun trait_name(named: IR21Named[IR21Deep]): String => named.name()

  fun recursive_trait_name(named: IR21Named[IR21Recursive]): String =>
    named.name()

  fun which(x: Any ref): String =>
    match x
    | let _: IR21Box[IR21Recursive] => "is recursive"
    | let _: IR21Box[IR21Deep] => "is deep"
    | let _: IR21Box[IR21OtherDeep] => "is other deep"
    | let _: IR21Box[IR21Union] => "is union"
    else
      "is something else"
    end

class IR22A
  var n: U64 = 0
  new iso create(n': U64) => n = n'
  fun get(): U64 => n
  fun val val_get(): U64 => n

primitive IR22Fwd
  fun go[U: IR22A iso](u: U): IR22A val => consume val u
  fun same[V](v: V): V^ => consume v

primitive IR22Run
  fun forward[T: IR22A iso](x: T): IR22A val => IR22Fwd.go[T](consume x)
  fun pass_converted[T: IR22A iso](x: T): IR22A val =>
    IR22Fwd.same(consume val x)
  fun consume_val[T: IR22A iso](x: T): IR22A val => consume val x
  fun recover_val[T: IR22A iso](x: T): IR22A val => recover val consume x end
  fun consume_tag[T: IR22A iso](x: T): IR22A tag => consume tag x
  fun chain_val[T: IR22A iso](x: T): IR22A val => (consume val x).>val_get()

  fun apply(out: _SyncOut) =>
    let case_label = "typeparam-cap-conversions-run"
    out.push(case_label, consume_val[IR22A iso](IR22A(1)).get().string())
    out.push(case_label, recover_val[IR22A iso](IR22A(2)).get().string())
    let a3: IR22A iso = IR22A(3)
    let id = digestof a3
    let t = consume_tag[IR22A iso](consume a3)
    out.push(case_label, if (digestof t) == id then "3" else "?" end)
    out.push(case_label, chain_val[IR22A iso](IR22A(4)).get().string())
    out.push(case_label, forward[IR22A iso](IR22A(5)).get().string())
    out.push(case_label, pass_converted[IR22A iso](IR22A(6)).get().string())
