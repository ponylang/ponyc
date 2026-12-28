trait val DA01Value
  fun value(): U32

trait DA01Special[A]
  fun number(x: U32 = 1): U32 => x
  fun number(x: U32 = 2): U32 iftype A <: U8 => x

  fun literal(x: DA01Value = object val is DA01Value fun value(): U32 => 1 end): U32 =>
    x.value()

  fun literal(x: DA01Value = object val is DA01Value fun value(): U32 => 2 end): U32
    iftype A <: U8
  =>
    x.value()

trait DA01Plain
  fun number(x: U32 = 2): U32 => x

  fun literal(x: DA01Value = object val is DA01Value fun value(): U32 => 2 end): U32 =>
    x.value()

trait DA01Both is (DA01Special[U8] & DA01Plain)

trait DA01Inherits is DA01Both

class DA01C is DA01Inherits
  new create() => None
  fun number(x: U32 = 7): U32 => x

  fun literal(x: DA01Value = object val is DA01Value fun value(): U32 => 7 end): U32 =>
    x.value()

primitive DA01Run
  fun apply(out: _SyncOut) =>
    let both: DA01Both = DA01C
    let inherits: DA01Inherits = DA01C
    out.push("ambiguous-method-default-argument-of-specialization", both.number().string())
    out.push("ambiguous-method-default-argument-of-specialization", both.literal().string())
    out.push("ambiguous-method-default-argument-of-specialization", inherits.number().string())
    out.push("ambiguous-method-default-argument-of-specialization", inherits.literal().string())

trait val DA02T0
  fun g(x: U8 = 10): U8

trait val DA02T1
  fun g(x: U8 = 20): U8

trait val DA02T01 is (DA02T0 & DA02T1)
trait val DA02T10 is (DA02T1 & DA02T0)
trait val DA02Deep is (DA02T10 & DA02T01 & DA02T0)

trait val DA02Max[A: Integer[A] val]
  fun h(x: U64 = A.max_value().u64()): U64

trait val DA02Max8and16 is (DA02Max[U8] & DA02Max[U16])
trait val DA02Max16and8 is (DA02Max[U16] & DA02Max[U8])

primitive DA02Five is (DA02Deep & DA02Max8and16 & DA02Max16and8)
  fun g(x: U8 = 5): U8 => x
  fun h(x: U64 = 55): U64 => x

primitive DA02Six is DA02Deep
  fun g(x: U8 = 6): U8 => x

primitive DA02Generic
  fun apply[X: DA02Deep](x: X): U8 => x.g()

primitive DA02Run
  fun apply(out: _SyncOut) =>
    let eight: DA02Deep =
      object val is DA02Deep
        fun g(x: U8 = 8): U8 => x
      end

    for deep in [as DA02Deep: DA02Five; DA02Six; eight].values() do
      let t01: DA02T01 = deep
      let t10: DA02T10 = deep
      let t0: DA02T0 = deep
      let t1: DA02T1 = deep
      let isect: (DA02T0 & DA02T1) = deep
      let results =
        [ t01.g(); t10.g(); t0.g(); t1.g(); isect.g(); deep.g()
          DA02Generic[DA02Deep](deep); t01.g(1); t10.g(1) ]
      out.push("combined-traits-with-other-default-arguments", " ".join(results.values()))
    end

    let max8: DA02Max8and16 = DA02Five
    let max16: DA02Max16and8 = DA02Five
    out.push("combined-traits-with-other-default-arguments", max8.h().string() + " " + max16.h().string())

interface DA03Maker
  new ref make_da03() ?

interface DA03MakerN
  new ref make_da03()

interface DA03Extra
  new ref extra_da03() ?

interface DA03Runner
  new ref create()

interface DA03PartialRunner
  new ref create()
  fun run_da03() ?

class DA03Total
  new ref make_da03() => None
  new ref create() => None
  new ref extra_da03() ? => error
  fun run_da03() ? => error

class DA03Partial
  new ref make_da03() ? => error

class DA03Guard
  let _log: Array[String]

  new create(log: Array[String]) =>
    _log = log

  fun ref dispose() =>
    _log.push("disposed")

primitive DA03Defaults
  fun made[A: DA03Maker ref](
    x: String =
      iftype A <: DA03MakerN ref then
        A.make_da03()
        "made"
      else
        "not made"
      end)
    : String
  =>
    x

  fun constructor[A: DA03Maker ref](
    x: String =
      iftype A <: DA03Extra ref then
        let log = Array[String]
        try
          with g = DA03Guard(log) do A.extra_da03()? end
        end
        try
          try error else A.extra_da03()? then log.push("then") end
        end
        ",".join(log.values())
      else
        "no extra"
      end)
    : String
  =>
    x

  fun method[A: DA03Runner ref](
    x: String =
      iftype A <: DA03PartialRunner ref then
        let log = Array[String]
        try
          with g = DA03Guard(log) do A.create().run_da03()? end
        end
        try
          try error else A.create().run_da03()? then log.push("then") end
        end
        ",".join(log.values())
      else
        "no run"
      end)
    : String
  =>
    x

primitive DA03Callers
  fun made[Z: DA03Maker ref](): String =>
    DA03Defaults.made[Z]()

  fun constructor[Z: DA03Maker ref](): String =>
    DA03Defaults.constructor[Z]()

  fun method[Z: DA03Runner ref](): String =>
    DA03Defaults.method[Z]()

class DA03Main
  let _out: _SyncOut
  var _failed: Bool = false

  new create(out: _SyncOut) =>
    _out = out
    check("made", DA03Callers.made[DA03Total](), "made")
    check("not made", DA03Callers.made[DA03Partial](), "not made")
    check("constructor", DA03Callers.constructor[DA03Total](), "disposed,then")
    check("method", DA03Callers.method[DA03Total](), "disposed,then")
    if not _failed then
      _out.push("default-argument-iftype-in-generic-caller", "ok")
    end

  fun ref check(name: String, actual: String, expected: String) =>
    if actual != expected then
      _failed = true
      _out.push("default-argument-iftype-in-generic-caller", "failed: " + name + ": " + actual)
    end

primitive DA03Run
  fun apply(out: _SyncOut) =>
    DA03Main(out)

primitive DA04P
  fun seq(x: U64 = (let y = U64(3); y + 1)): U64 => x
  fun cond(c: Bool, x: U64 = if true then let y = U64(5); y + 1 else 0 end):
    U64 => x
  fun vr(x: U64 = (var y = U64(1); y = y + 6; y)): U64 => x
  fun mat(x: U64 = match U64(3) | let y: U64 => y + 2 end): U64 => x
  fun nested(x: U64 = (let y = U64(10); DA04P.seq() + y)): U64 => x

class DA04Main
  var _wrong: I32 = 0

  new create(out: _SyncOut) =>
    let y: U64 = 100
    check(DA04P.seq(), 4)
    check(y, 100)
    check(DA04P.cond(true), 6)
    check(y, 100)
    check(DA04P.seq() + DA04P.seq(), 8)
    check(y, 100)
    check(DA04P.vr(), 7)
    check(y, 100)
    check(DA04P.mat(), 5)
    check(y, 100)
    check(DA04P.nested(), 14)
    check(y, 100)
    typed()
    if (_wrong) == 0 then out.push("default-argument-local-name-in-caller", "ok") else out.exit("default-argument-local-name-in-caller", _wrong) end

  fun ref typed() =>
    let y = Array[U64].init(42, 8)
    check(DA04P.seq(), 4)
    check(y.size().u64(), 8)

  fun ref check(got: U64, expected: U64) =>
    if got != expected then _wrong = _wrong + 1 end

primitive DA04Run
  fun apply(out: _SyncOut) =>
    DA04Main(out)

trait DA05M1
  fun q(a: I32 = 1): I32

trait DA05M2
  fun q(a: String): I32

trait DA05M3
  fun q(a: (I32 | None) = 2): I32

class DA05C is (DA05M1 & DA05M2 & DA05M3)
  fun q(a: (I32 | None | String) = None): I32 =>
    match a
    | let n: I32 => n
    else
      9
    end

type DA05Before is (DA05M2 & DA05M3)
type DA05OuterBefore is (DA05M1 & DA05Before)

class DA05F
  let _before: DA05OuterBefore = DA05C
  let _after: DA05OuterAfter = DA05C

  fun ref before(): I32 =>
    let g = _before~q()
    g()

  fun ref after(): I32 =>
    let g = _after~q()
    g()

  fun param_before(x: DA05OuterBefore): I32 =>
    let g = x~q()
    g()

  fun param_after(x: DA05OuterAfter): I32 =>
    let g = x~q()
    g()

  fun view_before(x: box->DA05OuterBefore): I32 =>
    let g = x~q()
    g()

  fun view_after(x: box->DA05OuterAfter): I32 =>
    let g = x~q()
    g()

type DA05After is (DA05M2 & DA05M3)
type DA05OuterAfter is (DA05M1 & DA05After)

primitive DA05Run
  fun apply(out: _SyncOut) =>
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.before().string())
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.after().string())
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.param_before(DA05C).string())
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.param_after(DA05C).string())
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.view_before(DA05C).string())
    out.push("default-argument-of-an-alias-in-an-intersection", DA05F.view_after(DA05C).string())

trait val DA06Num
  new val create()
  fun n(): U32

primitive DA06P8 is DA06Num
  fun n(): U32 => 8

primitive DA06P16 is DA06Num
  fun n(): U32 => 16

trait _DA06Base[A: DA06Num val]
  fun f(x: U32 = A.create().n()): U32 => x

trait _DA06Guarded[A: DA06Num val] is _DA06Base[A]
  fun f(x: U32 = A.create().n()): U32 iftype A <: DA06P8

trait _DA06Plain[A: DA06Num val] is _DA06Base[A]
  fun f(x: U32 = A.create().n()): U32

trait _DA06GuardedFirst is (_DA06Guarded[DA06P8] & _DA06Base[DA06P16])
trait _DA06PlainFirst is (_DA06Plain[DA06P8] & _DA06Base[DA06P16])
trait _DA06GuardedLast is (_DA06Base[DA06P16] & _DA06Guarded[DA06P8])
trait _DA06PlainLast is (_DA06Base[DA06P16] & _DA06Plain[DA06P8])

trait _DA06Guarded16[A: DA06Num val] is _DA06Base[DA06P16]
  fun f(x: U32 = A.create().n()): U32 iftype A <: DA06P8

trait _DA06Plain16[A: DA06Num val] is _DA06Base[DA06P16]
  fun f(x: U32 = A.create().n()): U32

trait _DA06GuardedSame is (_DA06Guarded16[DA06P8] & _DA06Base[DA06P8])
trait _DA06PlainSame is (_DA06Plain16[DA06P8] & _DA06Base[DA06P8])

trait _DA06Abstract[A: DA06Num val]
  fun f(x: U32 = A.create().n()): U32

trait _DA06TwoSets is (_DA06Abstract[DA06P8] & _DA06Abstract[DA06P16])

class _DA06OwnF is
  (_DA06GuardedFirst & _DA06PlainFirst & _DA06GuardedLast & _DA06PlainLast & _DA06GuardedSame &
  _DA06PlainSame & _DA06TwoSets)
  new create() => None
  fun f(x: U32 = 0): U32 => x

trait _DA06Covered[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => None
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _DA06CoveredN[P: Any val, A: DA06Num val] is _DA06Covered[P, P, A]

trait _DA06PlainCovered[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x

trait _DA06Other[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X

trait _DA06CoveredFirst is (_DA06CoveredN[U8, DA06P8] & _DA06Other[U8, U8, DA06P16])
trait _DA06PlainCoveredFirst is (_DA06PlainCovered[U8, U8, DA06P8] & _DA06Other[U8, U8, DA06P16])

trait _DA06CoveredTwoSets is (_DA06Other[U8, U8, DA06P8] & _DA06CoveredFirst)

trait _DA06Third[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X

trait _DA06CoveredLast is (_DA06Third[U8, U8, DA06P16] & _DA06CoveredN[U8, DA06P8])

trait _DA06NoBody[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _DA06NoBodyN[P: Any val, A: DA06Num val] is _DA06NoBody[P, P, A]
trait _DA06ThirdN[P: Any val, A: DA06Num val] is _DA06Third[P, P, A]
trait _DA06Direct is (_DA06NoBody[U8, U8, DA06P16] & _DA06NoBodyN[U8, DA06P8])
trait _DA06PlainDirect is (_DA06Third[U8, U8, DA06P16] & _DA06ThirdN[U8, DA06P8])

trait _DA06HasBody[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _DA06HasBodyN[P: Any val, A: DA06Num val] is _DA06HasBody[P, P, A]
trait _DA06OtherN[P: Any val, A: DA06Num val] is _DA06Other[P, P, A]
trait _DA06Through is (_DA06HasBodyN[U8, DA06P8] & _DA06HasBody[U8, U8, DA06P16])
trait _DA06PlainThrough is (_DA06OtherN[U8, DA06P8] & _DA06Other[U8, U8, DA06P16])

trait _DA06Always[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => None
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype X <: Any val => x

trait _DA06AlwaysN[P: Any val, A: DA06Num val] is _DA06Always[P, P, A]
trait _DA06Between[P: Any val, A: DA06Num val] is
  (_DA06AlwaysN[P, DA06P8] & _DA06Third[P, P, A])
trait _DA06Far is (_DA06Third[U8, U8, DA06P16] & _DA06Between[U8, DA06P16])
trait _DA06PlainBody[P: Any #share, Q: Any #share, A: DA06Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x

trait _DA06PlainBodyN[P: Any val, A: DA06Num val] is _DA06PlainBody[P, P, A]
trait _DA06PlainBetween[P: Any val, A: DA06Num val] is
  (_DA06PlainBodyN[P, DA06P8] & _DA06Third[P, P, A])
trait _DA06PlainFar is (_DA06Third[U8, U8, DA06P16] & _DA06PlainBetween[U8, DA06P16])

trait _DA06SecondNoBody is (_DA06Third[U8, U8, DA06P16] & _DA06NoBody[U8, U8, DA06P16])
trait _DA06LastNoBody is (_DA06SecondNoBody & _DA06NoBodyN[U8, DA06P8])

class _DA06OwnG[Z: U8] is
  (_DA06CoveredFirst & _DA06PlainCoveredFirst & _DA06CoveredTwoSets & _DA06CoveredLast &
  _DA06Direct & _DA06PlainDirect & _DA06Through & _DA06PlainThrough & _DA06Far & _DA06PlainFar &
  _DA06LastNoBody)
  new create() => None
  fun g[X: U8](x: U32 = 0): (U32 | None) => None
  fun g[X: U8](x: U32 = 0): (U32 | None) iftype Z <: X => x

primitive DA06Run
  fun apply(out: _SyncOut) =>
    let guarded_first: _DA06GuardedFirst = _DA06OwnF
    let plain_first: _DA06PlainFirst = _DA06OwnF
    let guarded_last: _DA06GuardedLast = _DA06OwnF
    let plain_last: _DA06PlainLast = _DA06OwnF
    let guarded_same: _DA06GuardedSame = _DA06OwnF
    let plain_same: _DA06PlainSame = _DA06OwnF
    let two_sets: _DA06TwoSets = _DA06OwnF
    out.push("default-argument-of-method-from-two-traits", "guarded first " + guarded_first.f().string())
    out.push("default-argument-of-method-from-two-traits", "plain first " + plain_first.f().string())
    out.push("default-argument-of-method-from-two-traits", "guarded last " + guarded_last.f().string())
    out.push("default-argument-of-method-from-two-traits", "plain last " + plain_last.f().string())
    out.push("default-argument-of-method-from-two-traits", "guarded same " + guarded_same.f().string())
    out.push("default-argument-of-method-from-two-traits", "plain same " + plain_same.f().string())
    out.push("default-argument-of-method-from-two-traits", "two sets " + two_sets.f().string())

    let covered: _DA06CoveredFirst = _DA06OwnG[U8]
    let plain_covered: _DA06PlainCoveredFirst = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "covered " + covered.g[U8]().string())
    out.push("default-argument-of-method-from-two-traits", "plain covered " + plain_covered.g[U8]().string())

    let covered_two_sets: _DA06CoveredTwoSets = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "covered two sets " + covered_two_sets.g[U8]().string())

    let covered_last: _DA06CoveredLast = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "covered last " + covered_last.g[U8]().string())

    let direct: _DA06Direct = _DA06OwnG[U8]
    let plain_direct: _DA06PlainDirect = _DA06OwnG[U8]
    let through: _DA06Through = _DA06OwnG[U8]
    let plain_through: _DA06PlainThrough = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "direct " + direct.g[U8]().string())
    out.push("default-argument-of-method-from-two-traits", "plain direct " + plain_direct.g[U8]().string())
    out.push("default-argument-of-method-from-two-traits", "through " + through.g[U8]().string())
    out.push("default-argument-of-method-from-two-traits", "plain through " + plain_through.g[U8]().string())

    let far: _DA06Far = _DA06OwnG[U8]
    let plain_far: _DA06PlainFar = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "far " + far.g[U8]().string())
    out.push("default-argument-of-method-from-two-traits", "plain far " + plain_far.g[U8]().string())

    let last_no_body: _DA06LastNoBody = _DA06OwnG[U8]
    out.push("default-argument-of-method-from-two-traits", "last no body " + last_no_body.g[U8]().string())

trait _DA07T
  fun f(x: U8 = 1): String

trait _DA07V
  fun f(x: U8): String

class _DA07Both is (_DA07T & _DA07V)
  new create() => None
  fun f(x: U8 = 2): String => "both " + x.string()

class _DA07OnlyV is _DA07V
  new create() => None
  fun f(x: U8): String => "only " + x.string()

primitive DA07Run
  fun apply(out: _SyncOut) =>
    let tv: (_DA07T & _DA07V) = _DA07Both
    let vt: (_DA07V & _DA07T) = _DA07Both
    out.push("default-argument-of-one-intersection-member", tv.f())
    out.push("default-argument-of-one-intersection-member", vt.f())

    for v in [as _DA07V: _DA07Both; _DA07OnlyV].values() do
      out.push("default-argument-of-one-intersection-member", v.f(3))
      match v
      | let both: (_DA07T & _DA07V) => out.push("default-argument-of-one-intersection-member", both.f())
      else
        out.push("default-argument-of-one-intersection-member", "not a _T")
      end
    end

class _DA08C

trait _DA08T
  fun f(x: U8 = 1): String

trait _DA08V
  fun f(x: U8): String

class _DA08Both is (_DA08T & _DA08V)
  new create() => None
  fun f(x: U8 = 2): String => "both " + x.string()

class _DA08OnlyV[A: Any #any*] is _DA08V
  new create() => None
  fun f(x: U8): String => "only " + x.string()

primitive DA08Run
  fun apply(out: _SyncOut) =>
    let vs = [as _DA08V: _DA08Both; _DA08OnlyV[_DA08C iso]; _DA08OnlyV[_DA08C iso^]]
    for v in vs.values() do
      match v
      | let both: (_DA08T & _DA08V) => out.push("default-argument-of-one-intersection-member-differing-in-ephemerality", both.f())
      else
        out.push("default-argument-of-one-intersection-member-differing-in-ephemerality", v.f(3))
      end
    end

trait _DA09T
  fun f(a0: U64 = 1000,
    a1: U64 = 1001,
    a2: U64 = 1002,
    a3: U64 = 1003,
    a4: U64 = 1004,
    a5: U64 = 1005,
    a6: U64 = 1006,
    a7: U64 = 1007,
    a8: U64 = 1008,
    a9: U64 = 1009,
    a10: U64 = 1010,
    a11: U64 = 1011,
    a12: U64 = 1012,
    a13: U64 = 1013,
    a14: U64 = 1014,
    a15: U64 = 1015,
    a16: U64 = 1016,
    a17: U64 = 1017,
    a18: U64 = 1018,
    a19: U64 = 1019,
    a20: U64 = 1020,
    a21: U64 = 1021,
    a22: U64 = 1022,
    a23: U64 = 1023,
    a24: U64 = 1024,
    a25: U64 = 1025,
    a26: U64 = 1026,
    a27: U64 = 1027,
    a28: U64 = 1028,
    a29: U64 = 1029,
    a30: U64 = 1030,
    a31: U64 = 1031,
    a32: U64 = 1032,
    a33: U64 = 1033,
    a34: U64 = 1034,
    a35: U64 = 1035,
    a36: U64 = 1036,
    a37: U64 = 1037,
    a38: U64 = 1038,
    a39: U64 = 1039,
    a40: U64 = 1040,
    a41: U64 = 1041,
    a42: U64 = 1042,
    a43: U64 = 1043,
    a44: U64 = 1044,
    a45: U64 = 1045,
    a46: U64 = 1046,
    a47: U64 = 1047,
    a48: U64 = 1048,
    a49: U64 = 1049,
    a50: U64 = 1050,
    a51: U64 = 1051,
    a52: U64 = 1052,
    a53: U64 = 1053,
    a54: U64 = 1054,
    a55: U64 = 1055,
    a56: U64 = 1056,
    a57: U64 = 1057,
    a58: U64 = 1058,
    a59: U64 = 1059,
    a60: U64 = 1060,
    a61: U64 = 1061,
    a62: U64 = 1062,
    a63: U64 = 1063,
    a64: U64 = 1064,
    a65: U64 = 1065,
    a66: U64 = 1066,
    a67: U64 = 1067,
    a68: U64 = 1068,
    a69: U64 = 1069): U64

class _DA09A is _DA09T
  new create() => None
  fun f(a0: U64 = 2000,
    a1: U64 = 2001,
    a2: U64 = 2002,
    a3: U64 = 2003,
    a4: U64 = 2004,
    a5: U64 = 2005,
    a6: U64 = 2006,
    a7: U64 = 2007,
    a8: U64 = 2008,
    a9: U64 = 2009,
    a10: U64 = 2010,
    a11: U64 = 2011,
    a12: U64 = 2012,
    a13: U64 = 2013,
    a14: U64 = 2014,
    a15: U64 = 2015,
    a16: U64 = 2016,
    a17: U64 = 2017,
    a18: U64 = 2018,
    a19: U64 = 2019,
    a20: U64 = 2020,
    a21: U64 = 2021,
    a22: U64 = 2022,
    a23: U64 = 2023,
    a24: U64 = 2024,
    a25: U64 = 2025,
    a26: U64 = 2026,
    a27: U64 = 2027,
    a28: U64 = 2028,
    a29: U64 = 2029,
    a30: U64 = 2030,
    a31: U64 = 2031,
    a32: U64 = 2032,
    a33: U64 = 2033,
    a34: U64 = 2034,
    a35: U64 = 2035,
    a36: U64 = 2036,
    a37: U64 = 2037,
    a38: U64 = 2038,
    a39: U64 = 2039,
    a40: U64 = 2040,
    a41: U64 = 2041,
    a42: U64 = 2042,
    a43: U64 = 2043,
    a44: U64 = 2044,
    a45: U64 = 2045,
    a46: U64 = 2046,
    a47: U64 = 2047,
    a48: U64 = 2048,
    a49: U64 = 2049,
    a50: U64 = 2050,
    a51: U64 = 2051,
    a52: U64 = 2052,
    a53: U64 = 2053,
    a54: U64 = 2054,
    a55: U64 = 2055,
    a56: U64 = 2056,
    a57: U64 = 2057,
    a58: U64 = 2058,
    a59: U64 = 2059,
    a60: U64 = 2060,
    a61: U64 = 2061,
    a62: U64 = 2062,
    a63: U64 = 2063,
    a64: U64 = 2064,
    a65: U64 = 2065,
    a66: U64 = 2066,
    a67: U64 = 2067,
    a68: U64 = 2068,
    a69: U64 = 2069): U64
  =>
    a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12 + a13 +
      a14 + a15 + a16 + a17 + a18 + a19 + a20 + a21 + a22 + a23 + a24 + a25 +
      a26 + a27 + a28 + a29 + a30 + a31 + a32 + a33 + a34 + a35 + a36 + a37 +
      a38 + a39 + a40 + a41 + a42 + a43 + a44 + a45 + a46 + a47 + a48 + a49 +
      a50 + a51 + a52 + a53 + a54 + a55 + a56 + a57 + a58 + a59 + a60 + a61 +
      a62 + a63 + a64 + a65 + a66 + a67 + a68 + a69

class _DA09B is _DA09T
  new create() => None
  fun f(a0: U64 = 3000,
    a1: U64 = 3001,
    a2: U64 = 3002,
    a3: U64 = 3003,
    a4: U64 = 3004,
    a5: U64 = 3005,
    a6: U64 = 3006,
    a7: U64 = 3007,
    a8: U64 = 3008,
    a9: U64 = 3009,
    a10: U64 = 3010,
    a11: U64 = 3011,
    a12: U64 = 3012,
    a13: U64 = 3013,
    a14: U64 = 3014,
    a15: U64 = 3015,
    a16: U64 = 3016,
    a17: U64 = 3017,
    a18: U64 = 3018,
    a19: U64 = 3019,
    a20: U64 = 3020,
    a21: U64 = 3021,
    a22: U64 = 3022,
    a23: U64 = 3023,
    a24: U64 = 3024,
    a25: U64 = 3025,
    a26: U64 = 3026,
    a27: U64 = 3027,
    a28: U64 = 3028,
    a29: U64 = 3029,
    a30: U64 = 3030,
    a31: U64 = 3031,
    a32: U64 = 3032,
    a33: U64 = 3033,
    a34: U64 = 3034,
    a35: U64 = 3035,
    a36: U64 = 3036,
    a37: U64 = 3037,
    a38: U64 = 3038,
    a39: U64 = 3039,
    a40: U64 = 3040,
    a41: U64 = 3041,
    a42: U64 = 3042,
    a43: U64 = 3043,
    a44: U64 = 3044,
    a45: U64 = 3045,
    a46: U64 = 3046,
    a47: U64 = 3047,
    a48: U64 = 3048,
    a49: U64 = 3049,
    a50: U64 = 3050,
    a51: U64 = 3051,
    a52: U64 = 3052,
    a53: U64 = 3053,
    a54: U64 = 3054,
    a55: U64 = 3055,
    a56: U64 = 3056,
    a57: U64 = 3057,
    a58: U64 = 3058,
    a59: U64 = 3059,
    a60: U64 = 3060,
    a61: U64 = 3061,
    a62: U64 = 3062,
    a63: U64 = 3063,
    a64: U64 = 3064,
    a65: U64 = 3065,
    a66: U64 = 3066,
    a67: U64 = 3067,
    a68: U64 = 3068,
    a69: U64 = 3069): U64
  =>
    a0 + a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10 + a11 + a12 + a13 +
      a14 + a15 + a16 + a17 + a18 + a19 + a20 + a21 + a22 + a23 + a24 + a25 +
      a26 + a27 + a28 + a29 + a30 + a31 + a32 + a33 + a34 + a35 + a36 + a37 +
      a38 + a39 + a40 + a41 + a42 + a43 + a44 + a45 + a46 + a47 + a48 + a49 +
      a50 + a51 + a52 + a53 + a54 + a55 + a56 + a57 + a58 + a59 + a60 + a61 +
      a62 + a63 + a64 + a65 + a66 + a67 + a68 + a69

primitive DA09Run
  fun apply(out: _SyncOut) =>
    for t in [as _DA09T: _DA09A; _DA09B].values() do
      out.push("default-argument-of-receivers-own-method-many-parameters", t.f(1 where a64 = 2, a69 = 3).string())
      out.push("default-argument-of-receivers-own-method-many-parameters", t.f().string())
    end

trait val _DA10Bar
trait val _DA10Qux

class _DA10NeedBar[T: _DA10Bar val]
  new create() => None
  fun size(): USize => 1

class _DA10C[A: Any val]
  new create() => None
  fun f(x: USize = _DA10NeedBar[A].size() + 10): USize iftype A <: _DA10Bar => x
  fun f(x: USize = 0): USize => 100 + x

primitive _DA10P
  fun f[A: Any val](a: A,
    y: USize = iftype A <: _DA10Qux then _DA10NeedBar[A].size() + 1 else 3 end): USize
    iftype A <: _DA10Bar
  =>
    y
  fun f[A: Any val](a: A, y: USize = 0): USize => 100 + y

class _DA10Own[A: Any val]
  new create() => None
  fun call(): USize => f()
  fun f(x: USize = 7): USize iftype A <: _DA10Bar => x
  fun f(x: USize = 0): USize => 100 + x

trait _DA10HasF
  fun f(x: USize = 1000): USize
class _DA10Inherits[A: Any val] is _DA10HasF
  new create() => None
  fun f(x: USize = 8): USize iftype A <: _DA10Bar => x
  fun f(x: USize = 0): USize => 100 + x

primitive _DA10G[A: Any val]
  fun of_type(): USize => _DA10C[A].f()
  fun of_method(a: A): USize => _DA10P.f[A](a)

primitive _DA10B is _DA10Bar
primitive _DA10BQ is (_DA10Bar & _DA10Qux)

primitive DA10Run
  fun apply(out: _SyncOut) =>
    out.push("default-argument-of-selected-specialization", _DA10C[_DA10B].f().string() + " " + _DA10G[_DA10B].of_type().string())
    out.push("default-argument-of-selected-specialization", _DA10C[U8].f().string() + " " + _DA10G[U8].of_type().string())
    out.push("default-argument-of-selected-specialization", _DA10P.f[_DA10B](_DA10B).string() + " " + _DA10G[_DA10B].of_method(_DA10B).string())
    out.push("default-argument-of-selected-specialization", _DA10P.f[_DA10BQ](_DA10BQ).string() + " "
      + _DA10G[_DA10BQ].of_method(_DA10BQ).string())
    out.push("default-argument-of-selected-specialization", _DA10P.f[U8](0).string() + " " + _DA10G[U8].of_method(0).string())
    out.push("default-argument-of-selected-specialization", _DA10Own[_DA10B].call().string() + " " + _DA10Own[U8].call().string())
    let b: _DA10HasF = _DA10Inherits[_DA10B]
    let u: _DA10HasF = _DA10Inherits[U8]
    out.push("default-argument-of-selected-specialization", b.f().string() + " " + u.f().string())

class DA11Cell[A: Any #any*]

interface DA11I
  fun f_da11(x: U8 = 1): U8

class DA11Other
  new create() => None
  fun f_da11(x: U8 = 2): U8 => x

class DA11D[A: Any #any]
  new create() => None
  fun f_da11(x: U8): U8 => x
  fun f_da11(x: U8 = 7): U8 iftype A <: DA11Cell[String iso] ref => x

primitive DA11Run
  fun apply(out: _SyncOut) =>
    let i: DA11I = DA11Other
    out.push("default-argument-of-type-differing-from-unused-type-in-ephemerality", i.f_da11().string())
    out.push("default-argument-of-type-differing-from-unused-type-in-ephemerality", DA11D[DA11Cell[String iso^] ref].f_da11(1).string())

class DA12Cell[A: Any #any*]

trait DA12T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: DA12Cell[String iso] ref => x

class DA12D[A: Any #any] is DA12T[A]
  new create() => None

primitive DA12Run
  fun apply(out: _SyncOut) =>
    out.push("default-argument-of-types-differing-in-ephemerality-class", DA12D[DA12Cell[String iso] ref].f().string())
    out.push("default-argument-of-types-differing-in-ephemerality-class", DA12D[DA12Cell[String iso^] ref].f(1).string())

class DA13Cell[A: Any #any*]

interface DA13I
  fun f_da13(x: U8 = 1): U8

class DA13D[A: Any #any]
  new create() => None
  fun f_da13(x: U8): U8 => x
  fun f_da13(x: U8 = 7): U8 iftype A <: DA13Cell[String iso] ref => x

primitive DA13Run
  fun apply(out: _SyncOut) =>
    let i: DA13I = DA13D[DA13Cell[String iso] ref]
    out.push("default-argument-of-types-differing-in-ephemerality-interface", i.f_da13().string())
    out.push("default-argument-of-types-differing-in-ephemerality-interface", DA13D[DA13Cell[String iso^] ref].f_da13(1).string())

class DA14Cell[A: Any #any*]

trait DA14T[A: Any #any]
  fun f(x: U8): U8 => x
  fun f(x: U8 = 7): U8 iftype A <: DA14Cell[String iso] ref => x

class DA14D[A: Any #any] is DA14T[A]
  new create() => None

primitive DA14Run
  fun apply(out: _SyncOut) =>
    let b: DA14T[DA14Cell[String iso] ref] = DA14D[DA14Cell[String iso] ref]
    out.push("default-argument-of-types-differing-in-ephemerality-trait", b.f().string())
    let a: DA14T[DA14Cell[String iso^] ref] = DA14D[DA14Cell[String iso^] ref]
    out.push("default-argument-of-types-differing-in-ephemerality-trait", a.f(1).string())

interface DA15Short
  fun f_da15(): U8

interface DA15Long
  fun f_da15(x: U8 = 1): U8

class DA15C
  new create() => None
  fun f_da15(x: U8 = 2): U8 => x

class DA15D
  new create() => None
  fun f_da15(): U8 => 9

primitive DA15G
  fun g[A: DA15Short ref](a: A): U8 => a.f_da15()

primitive DA15Run
  fun apply(out: _SyncOut) =>
    let l: DA15Long = DA15C
    out.push("extra-default-argument-in-generic-code", DA15G.g[DA15Long](l).string())
    out.push("extra-default-argument-in-generic-code", DA15G.g[DA15C](DA15C).string())
    out.push("extra-default-argument-in-generic-code", DA15G.g[DA15D](DA15D).string())
    out.push("extra-default-argument-in-generic-code", DA15G.g[DA15Short](DA15C).string())
    out.push("extra-default-argument-in-generic-code", DA15G.g[(DA15C | DA15D)](DA15C).string() + DA15G.g[(DA15C | DA15D)](DA15D).string())

interface DA16I1
  fun f_da16(a: U8, b: U8 = 0): U8

interface DA16I2
  fun f_da16(a: U8): U8

class DA16C
  new create() => None
  fun f_da16(a: U8, b: U8 = 5): U8 => a + b

primitive DA16Run
  fun apply(out: _SyncOut) =>
    let x: (DA16I1 & DA16I2) = DA16C
    out.push("extra-default-argument-in-intersection", x.f_da16(1).string())
    let y: (DA16I2 & DA16I1) = DA16C
    out.push("extra-default-argument-in-intersection", y.f_da16(1).string() + y.f_da16(1, 2).string())

interface DA17Make
  new create()

class DA17C
  let n: U8
  new create(n': U8 = 4) => n = n'
  fun get_da17(): U8 => n

interface DA17Get
  new create()
  fun get_da17(): U8

primitive DA17G
  fun g[A: DA17Get ref](): U8 => A.create().get_da17()

primitive DA17Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-argument-of-constructor", DA17G.g[DA17C]().string())

class val DA18C
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: DA18C box, strict: Bool = true): Bool => strict and (n == that.n)
  fun ne(that: DA18C box): Bool => not eq(that)

primitive DA18G
  fun same[A: Equatable[A] #read](x: A, y: A): Bool =>
    match x
    | y => true
    else
      false
    end

primitive DA18Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-argument-of-eq-in-generic-match", DA18G.same[DA18C](DA18C(1), DA18C(1)).string())
    out.push("extra-default-argument-of-eq-in-generic-match", DA18G.same[DA18C](DA18C(1), DA18C(2)).string())

interface val DA19SameAs
  fun eq(that: DA19C box): Bool

class val DA19C
  let n: U8
  new val create(n': U8) => n = n'
  fun eq(that: DA19C box, add: U8 = 1): Bool => n == (that.n + add)

primitive DA19P
  fun v(p: DA19SameAs, c: DA19C): String =>
    match c
    | p => "yes"
    else "no"
    end

primitive DA19Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-argument-of-eq-in-match", DA19P.v(DA19C(3), DA19C(2)) + DA19P.v(DA19C(2), DA19C(2)))

interface val DA20I1
  fun f_da20[A: (U8 | U16)](x: A, b: U8 = 0): String

interface val DA20I2
  fun f_da20[A: Any val](x: A): String

class val DA20K
  new val create() => None
  fun f_da20[A: Any val](x: A, b: U8 = 1): String => b.string()

primitive DA20P
  fun apply(u: (DA20I1 & DA20I2), s: String): String => u.f_da20(s)
  fun other(u: (DA20I2 & DA20I1), s: String): String => u.f_da20(s)

primitive DA20Run
  fun apply(out: _SyncOut) => out.push("extra-default-argument-of-inferred-member", DA20P(DA20K, "s") + DA20P.other(DA20K, "s"))

interface val DA21J1
  fun f_da21(x: U32 = 1): U32

interface val DA21J2
  fun f_da21(x: U32): U32

primitive DA21Z
  fun f_da21(): U32 => 0

primitive DA21Y
  fun f_da21(x: U32 = 5): U32 => x

primitive DA21P
  fun one(u: ((DA21J1 & DA21J2) | DA21Z)): U32 => u.f_da21()
  fun two(u: ((DA21J2 & DA21J1) | DA21Z)): U32 => u.f_da21()
  fun three(u: (DA21Z | (DA21J2 & DA21J1))): U32 => u.f_da21()

primitive DA21Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-argument-of-intersection-in-union",
      DA21P.one(DA21Z).string() + DA21P.two(DA21Z).string() + DA21P.three(DA21Y).string()
        + DA21P.one(DA21Y).string())

class DA22V
  let n: U32
  new create(n': U32) => n = n'
  fun add(o: DA22V box, x: U32 = 1): U32 => n + o.n + x

interface DA22Add
  fun add(o: DA22V box): U32

primitive DA22G
  fun apply[T: DA22Add #read](t: T, o: DA22V): U32 => t + o

primitive DA22Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-argument-of-operator", DA22G[DA22V](DA22V(2), DA22V(3)).string())
    let a: DA22Add = DA22V(4)
    out.push("extra-default-argument-of-operator", (a + DA22V(5)).string())

interface DA23Part
  fun f_da23(): U32 ?

class DA23P1
  new create() => None
  fun f_da23(x: U32 = 1): U32 ? => if x == 0 then error else x end

class DA23P2
  new create() => None
  fun f_da23(x: U32 = 0): U32 ? => if x == 0 then error else x end

interface val DA23Shown
  fun string(): String

trait DA23T
  fun f_da23(a: U32): U32
  fun go(): U32 => f_da23(1) + this.f_da23(2)

class DA23C is DA23T
  new create() => None
  fun f_da23(a: U32, b: U32 = 5): U32 => a + b

interface DA23Chain
  fun ref add_da23(): None
  fun total_da23(): U32

class DA23Adds
  var n: U32 = 0
  new create() => None
  fun ref add_da23(x: U32 = 2, y: U32 = 3): None => n = n + x + y
  fun total_da23(): U32 => n

interface DA23Kind
  fun kind_da23(): String

class DA23S[A: Any val]
  new create() => None
  fun kind_da23(x: String = "other"): String => x
  fun kind_da23(x: String = "number"): String iftype A <: U8 => "a " + x

class DA23Nested
  new create() => None
  fun kind_da23(x: String = DA23K(DA23S[U8])): String => "nested " + x

primitive DA23K
  fun apply(k: DA23Kind): String => k.kind_da23()

primitive DA23Calls
  fun part[A: DA23Part ref](a: A): String =>
    try a.f_da23()?.string() else "error" end
  fun chain[A: DA23Chain ref](a: A): U32 =>
    a.>add_da23().>add_da23().total_da23()

primitive DA23Run
  fun apply(out: _SyncOut) =>
    let p1: DA23Part = DA23P1
    let p2: DA23Part = DA23P2
    out.push("extra-default-argument-shapes", try p1.f_da23()?.string() else "error" end)
    out.push("extra-default-argument-shapes", try p2.f_da23()?.string() else "error" end)
    out.push("extra-default-argument-shapes", DA23Calls.part[DA23P1](DA23P1) + " " + DA23Calls.part[DA23P2](DA23P2))
    let s: DA23Shown = U8(7)
    out.push("extra-default-argument-shapes", s.string())
    out.push("extra-default-argument-shapes", DA23C.go().string())
    let c: DA23Chain = DA23Adds
    out.push("extra-default-argument-shapes", c.>add_da23().total_da23().string())
    out.push("extra-default-argument-shapes", DA23Calls.chain[DA23Adds](DA23Adds).string())
    out.push("extra-default-argument-shapes", DA23K(DA23S[U8]) + ", " + DA23K(DA23S[U16]) + ", " + DA23K(DA23Nested))

class DA24A
  new create() => None
  fun string(): String => "A"

class DA24B
  new create() => None
  fun string(excited: Bool = false): String =>
    "B" + (if excited then "!" else "" end)

class DA24C2
  new create() => None
  fun string(n: U8 = 3, s: String = "c"): String => s + n.string()

primitive DA24P
  fun ab(x: (DA24A | DA24B)): String => x.string()
  fun ba(x: (DA24B | DA24A)): String => x.string()
  fun abc(x: (DA24B | DA24C2 | DA24A)): String => x.string()

primitive DA24Run
  fun apply(out: _SyncOut) =>
    out.push("extra-default-arguments-in-union", DA24P.ab(DA24A) + DA24P.ab(DA24B) + DA24P.ba(DA24A) + DA24P.ba(DA24B))
    out.push("extra-default-arguments-in-union", DA24P.abc(DA24A) + DA24P.abc(DA24B) + DA24P.abc(DA24C2))

interface DA25HasF
  fun f_da25(): String

primitive DA25A
  fun f_da25(x: String = "a"): String => x

primitive DA25B
  fun f_da25(x: U32 = 1): String => x.string()

primitive DA25C
  fun f_da25(): String => "c"

primitive DA25G
  fun apply[T: DA25HasF val](t: T): String => t.f_da25()

primitive DA25P
  fun abc(u: (DA25A | DA25B | DA25C)): String => u.f_da25()
  fun cab(u: (DA25C | DA25A | DA25B)): String => u.f_da25()
  fun acb(u: (DA25A | DA25C | DA25B)): String => u.f_da25()

primitive DA25Run
  fun apply(out: _SyncOut) =>
    let u: (DA25A | DA25B) = DA25B
    out.push("extra-default-arguments-of-different-types-in-union", DA25G[(DA25A | DA25B)](u))
    out.push("extra-default-arguments-of-different-types-in-union",
      DA25P.abc(DA25A) + DA25P.abc(DA25B) + DA25P.abc(DA25C) + DA25P.cab(DA25A) + DA25P.cab(DA25B) + DA25P.cab(DA25C)
        + DA25P.acb(DA25A) + DA25P.acb(DA25B) + DA25P.acb(DA25C))

class val DA26X
  let n: U8
  new val create(n': U8) => n = n'

interface val DA26Eq1
  fun eq(that: DA26X box): Bool

class val DA26A
  new val create() => None
  fun eq(that: DA26X box, y: String = "a"): Bool => that.n == 1

class val DA26B
  new val create() => None
  fun eq(that: DA26X box, y: U32 = 1): Bool => that.n == 2

primitive DA26G
  fun m[T: DA26Eq1 val](p: T, x: DA26X): Bool =>
    match x
    | p => true
    else false
    end

primitive DA26Run
  fun apply(out: _SyncOut) =>
    let u: (DA26A | DA26B) = DA26A
    out.push("extra-default-arguments-of-different-types-of-eq", DA26G.m[(DA26A | DA26B)](u, DA26X(1)).string())

interface val DA27Named
  fun apply(name: String, size: U8): String
interface val DA27Tagged
  fun apply(name: String, size: (U8 | None)): String
  fun kind_da27(): String
interface val DA27Sized
  fun ref apply(size: U8, name: String): String
  fun other_da27()

class val DA27Both
  fun apply(name: (String | U8), size: (U8 | None | String)): String =>
    name.string() + ":" + size.string()
  fun kind_da27(): String => "both"
  fun other_da27() => None

primitive DA27Run
  fun apply(out: _SyncOut) =>
    let a: (DA27Named & DA27Tagged & DA27Sized) = DA27Both
    let b: (DA27Sized & DA27Tagged & DA27Named) = DA27Both
    out.push("named-args-of-union-and-intersection", a(where size = 7, name = "a"))
    out.push("named-args-of-union-and-intersection", b(where size = 8, name = "b"))
    out.push("named-args-of-union-and-intersection", b(where name = "c", size = None))
    out.push("named-args-of-union-and-intersection", c[(DA27Named & DA27Tagged)](DA27Both))
    out.push("named-args-of-union-and-intersection", d(DA27Both))

  fun c[X: (DA27Tagged & DA27Named)](x: X): String => x(where size = 9, name = "d")
  fun d(x: (DA27Named | DA27Tagged)): String => x(where size = 10, name = "e")

class DA28Note

interface DA28AnyText
  fun put_da28[T: Stringable val](value: T, width: U32, height: U32): U32
interface DA28Numbers
  fun put_da28[T: Real[T] val](value: T, height: U32, width: U32): U32

class DA28Generic
  fun put_da28[T: Any val](value: T, width: U32, height: U32): U32 =>
    (width * 10) + height

interface DA28DefaultText
  fun put_da28[T: Stringable val = String](value: T, width: U32, height: U32): U32
interface DA28AnyCapText
  fun put_da28[T: Stringable box](value: T, width: U32, height: U32): U32

class DA28AnyCap
  fun put_da28[T: Any #read](value: T, width: U32, height: U32): U32 =>
    (width * 10) + height

interface DA28Reads
  fun box put_da28(width: U32, height: U32, note: DA28Note box): U32
  fun reads_da28() => None
interface DA28Writes
  fun ref put_da28(height: U32, width: U32, note: DA28Note box): U32
  fun writes_da28() => None

class DA28Board
  fun box put_da28(width: U32, height: U32, note: DA28Note box): U32 =>
    (width * 10) + height
  fun reads_da28() => None
  fun writes_da28() => None

interface DA28Sized
  fun put_da28(width: U32, height: U32): U32
  fun sized_da28() => None
interface DA28Tall
  fun put_da28(height: U32, width: U32): U32
  fun tall_da28() => None
interface DA28Plain
  fun put_da28(width: U32, height: U32): U32

class val DA28Box is DA28Plain
  fun put_da28(width: U32, height: U32): U32 => (width * 10) + height

primitive DA28Narrowed
  fun by_iftype[A: ((DA28Sized ref & DA28Tall ref) | DA28Plain val)](x: A): U32 =>
    iftype A <: Any val then x.put_da28(where height = 2, width = 1) else 0 end

  fun by_guard[A: ((DA28Sized ref & DA28Tall ref) | DA28Plain val)](x: A): U32 => 0
  fun by_guard[A: ((DA28Sized ref & DA28Tall ref) | DA28Plain val)](x: A): U32
    iftype A <: Any val
  =>
    x.put_da28(where height = 2, width = 1)

class DA28Main
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    let generic: (DA28AnyText & DA28Numbers) = DA28Generic
    show("inferred", generic.put_da28("hi" where width = one(), height = two()))
    show("inferred, swapped",
      generic.put_da28("hi" where height = two(), width = one()))
    let partial = generic~put_da28("hi")
    show("partial", partial(where height = two(), width = one()))

    let default: (DA28DefaultText & DA28Numbers) = DA28Generic
    show("default", default.put_da28("hi" where height = two(), width = one()))
    let any_cap: (DA28AnyCapText & DA28Numbers) = DA28AnyCap
    show("capability", any_cap.put_da28("hi" where height = two(), width = one()))

    let board: (DA28Reads trn & DA28Writes trn) = recover trn DA28Board end
    let note: DA28Note ref = DA28Note
    show("not sendable",
      board.put_da28(where width = one(), height = two(), note = note))
    show("not sendable, swapped",
      board.put_da28(where note = note, height = two(), width = one()))
    let bound = board~put_da28(where note = note)
    show("bound", bound(where height = two(), width = one()))

    show("iftype", DA28Narrowed.by_iftype[DA28Box](DA28Box))
    show("guard", DA28Narrowed.by_guard[DA28Box](DA28Box))

  fun ref one(): U32 =>
    _out.push("named-arguments-from-methods-that-can-run", "one")
    1

  fun ref two(): U32 =>
    _out.push("named-arguments-from-methods-that-can-run", "two")
    2

  fun ref show(what: String, result: U32) =>
    _out.push("named-arguments-from-methods-that-can-run", what + ": " + result.string())

primitive DA28Run
  fun apply(out: _SyncOut) =>
    DA28Main(out)

primitive DA29A
  fun f(x: String = "a"): String => x

primitive DA29B
  fun f(x: U32 = 1): String => x.string()

primitive DA29P
  fun ab(u: (DA29A | DA29B)): String => u.f()
  fun ba(u: (DA29B | DA29A)): String => u.f()

primitive DA29Run
  fun apply(out: _SyncOut) =>
    out.push("omitted-arguments-of-different-types-in-union", DA29P.ab(DA29A) + DA29P.ab(DA29B) + DA29P.ba(DA29A) + DA29P.ba(DA29B))

trait DA30M1
  fun q(a: I32 = 3): I32

trait DA30M2
  fun q(a: String): I32

trait DA30M3
  fun q(a: (I32 | None) = 2): I32

type DA30Inner is (DA30M2 & DA30M3)
type DA30Outer is (DA30M1 & DA30Inner & DA30Inner)

class DA30C is (DA30M1 & DA30M2 & DA30M3)
  fun q(a: (I32 | None | String) = None): I32 =>
    match a
    | let n: I32 => n
    else 1 end

class DA30F
  let _o: DA30Outer = DA30C

  fun field(): I32 => _o~q()()
  fun view(x: box->DA30Outer): I32 => x~q()()
  fun direct(x: DA30Outer): I32 => x~q()()

primitive DA30Run
  fun apply(out: _SyncOut) =>
    let r = (DA30F.field() * 100) + (DA30F.view(DA30C) * 10) + DA30F.direct(DA30C)
    out.exit("repeated-alias-keeps-default-argument", r)
