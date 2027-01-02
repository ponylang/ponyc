type MP01A5[A: Any val] is Array[Array[Array[Array[Array[A] val] val] val] val] val

primitive MP01Run
  fun apply(out: _SyncOut) =>
    f(out,
      recover val Array[Array[Array[Array[Array[U16] val] val] val] val] end)

  fun f(out: _SyncOut, x: (MP01A5[U8] | MP01A5[U16])) =>
    match x
    | let _: MP01A5[U8] => out.push("match-arrays-nested-five-levels", "1")
    | let _: MP01A5[U16] => out.push("match-arrays-nested-five-levels", "2")
    end

primitive MP02Run
  fun apply(out: _SyncOut) =>
    let x: (U8 | U16 | U32) = U8(1)
    match x
    | let a: U8 =>
      out.exit("match-cases-triple-union", 1)
    | let b: U16 =>
      out.exit("match-cases-triple-union", 2)
    | let c: U32 =>
      out.exit("match-cases-triple-union", 3)
    end

trait MP03HasT1
  fun ref change(): U8

trait MP03HasT3

class MP03B is MP03HasT3
  new create() => None

class MP03AB is (MP03HasT1 & MP03HasT3)
  var _n: U8 = 0

  new create() => None

  fun ref change(): U8 =>
    _n = _n + 1
    _n

primitive MP03P
  fun one[X: (MP03B val | MP03AB ref), W: (X & MP03HasT3 #any)](w: W): U8 =>
    match w
    | let y: MP03HasT1 ref => y.change()
    else
      100
    end

  fun both[X: (MP03B val | MP03AB ref), W: (X & MP03HasT3 #any)](w: W): U8 =>
    match w
    | let y: (MP03HasT1 ref & MP03HasT3 ref) => y.change()
    else
      100
    end

primitive MP03Run
  fun apply(out: _SyncOut) =>
    let ab = MP03AB
    let b: MP03B val = MP03B
    out.push("match-constraint-with-union-and-capability-set", MP03P.one[MP03AB ref, MP03AB ref](ab).string())
    out.push("match-constraint-with-union-and-capability-set", MP03P.both[MP03AB ref, MP03AB ref](ab).string())
    out.push("match-constraint-with-union-and-capability-set", MP03P.one[MP03B val, MP03B val](b).string())
    out.push("match-constraint-with-union-and-capability-set", MP03P.both[MP03B val, MP03B val](b).string())

class MP04K
  let n: U8
  new val create(n': U8) => n = n'

interface MP04TakesK
  fun eq(that: MP04K tag): Bool
  fun takes_k_mp04(): None

interface MP04TakesNumber
  fun eq(that: U8): Bool
  fun takes_number_mp04(): None

interface MP04TakesNumberOrK
  fun eq(that: (U8 | MP04K iso)): Bool
  fun takes_number_or_k_mp04(): None

interface MP04TakesTuple
  fun eq(that: (None, U8)): Bool
  fun takes_tuple_mp04(): None

interface MP04TakesTupleOrK
  fun eq(that: ((None, U8) | MP04K iso)): Bool
  fun takes_tuple_or_k_mp04(): None

interface MP04TakesNumberOrNone
  fun eq(that: (U8 | None)): Bool
  fun takes_number_or_none_mp04(): None

interface MP04TakesNumberOrString
  fun eq(that: (U8 | String)): Bool
  fun takes_number_or_string_mp04(): None

class MP04KOrNumber
  fun eq(that: (MP04K tag | U8)): Bool =>
    match that | let n: U8 => n == 7 else false end
  fun takes_k_mp04() => None
  fun takes_number_mp04() => None

class MP04NumberOrK
  fun eq(that: (U8 | MP04K iso)): Bool =>
    match that | let n: U8 => n == 8 else false end
  fun takes_number_or_k_mp04() => None

class MP04KOrTuple
  fun eq(that: (MP04K tag | (None, U8))): Bool =>
    match that | (_, let n: U8) => n == 7 else false end
  fun takes_k_mp04() => None
  fun takes_tuple_mp04() => None

class MP04TupleOrK
  fun eq(that: ((None, U8) | MP04K iso)): Bool =>
    match that | (_, let n: U8) => n == 8 else false end
  fun takes_tuple_or_k_mp04() => None

class MP04NumberOrNone
  fun eq(that: (U8 | None)): Bool =>
    match that | let n: U8 => n == 7 else false end
  fun takes_number_or_none_mp04() => None

class MP04NumberOrString
  fun eq(that: (U8 | String)): Bool =>
    match that | let n: U8 => n == 8 else false end
  fun takes_number_or_string_mp04() => None

primitive MP04Run
  fun apply(out: _SyncOut) =>
    for n in [as U8: 7; 8].values() do
      out.push("match-eq-of-members-with-different-parameters", n.string() + " number " +
        number(MP04KOrNumber, n).string() + " " +
        number(MP04NumberOrK, n).string())
      out.push("match-eq-of-members-with-different-parameters", n.string() + " tuple " +
        tuple(MP04KOrTuple, (None, n)).string() + " " +
        tuple(MP04TupleOrK, (None, n)).string())
      out.push("match-eq-of-members-with-different-parameters", n.string() + " part " +
        part(MP04NumberOrNone, n).string() + " " +
        part(MP04NumberOrString, n).string())
    end

  fun number(p: ((MP04TakesK & MP04TakesNumber) | MP04TakesNumberOrK), x: U8): Bool =>
    match x | p => true else false end

  fun tuple(p: ((MP04TakesK & MP04TakesTuple) | MP04TakesTupleOrK), x: (None, U8)): Bool =>
    match x | p => true else false end

  fun part(p: (MP04TakesNumberOrNone | MP04TakesNumberOrString), x: U8): Bool =>
    match x | p => true else false end

type MP05N is (U8 | U16)

primitive MP05P
  fun f[A: Any val, B: Any val, C: Any val](
    x: ((A | B), (A | B), C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C, C,
      C, C)): String
  =>
    match \exhaustive\ x
    | (let y: A, let z: A, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "AA"
    | (let y: A, let z: B, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "AB"
    | (let y: B, let z: A, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "BA"
    | (_, _, let a: U8, let b: U8, let c: U8, let d: U8, _, _, _, _, _, _, _, _,
      _, _, _, _, _, _, _, _) => "0"
    | (_, _, _, _, _, _, let a: U8, let b: U8, let c: U8, let d: U8, _, _, _, _,
      _, _, _, _, _, _, _, _) => "1"
    | (_, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8, let c: U8, let d: U8,
      _, _, _, _, _, _, _, _) => "2"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8, let b: U8,
      let c: U8, let d: U8, _, _, _, _) => "3"
    | (_, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, let a: U8,
      let b: U8, let c: U8, let d: U8) => "4"
    | (let y: B, let z: B, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _, _,
      _, _) => "BB"
    end

primitive MP05Run
  fun apply(out: _SyncOut) =>
    let n: U16 = 1
    out.push("match-exhaustive-after-too-many-combinations", MP05P.f[String, Bool, MP05N]((true, "s", n, n, n, n, n, n, n, n, n, n,
      n, n, n, n, n, n, n, n, n, n)))
    out.push("match-exhaustive-after-too-many-combinations", MP05P.f[String, Bool, MP05N]((true, true, n, n, n, n, n, n, n, n, n,
      n, n, n, n, n, n, n, n, n, n, n)))

class MP06C1 fun one(): I32 => 1
class MP06C2 fun two(): I32 => 2
class MP06C3 fun three(): I32 => 3

primitive MP06Foo
  fun apply(c': (MP06C1 | MP06C2 | (MP06C3, Bool))): I32 =>
    match \exhaustive\ c'
    | let c: MP06C1 => c.one()
    | let _: MP06C2 => 2
    | (let c: MP06C3, let _: Bool) => c.three()
    end

primitive MP06Run
  fun apply(out: _SyncOut) =>
    out.exit("match-exhaustive-all-cases-including-dont-care-and-tuple", MP06Foo((MP06C3, true)))

primitive MP07G[A]
primitive MP07H[A]

primitive MP07Run
  fun apply(out: _SyncOut) =>
    out.push("match-exhaustive-generic-primitives", f(MP07G[U8]))
    out.push("match-exhaustive-generic-primitives", f(MP07H[U8]))
    out.push("match-exhaustive-generic-primitives", g[U16](MP07G[U16]))

  fun f(x: (MP07G[U8] | MP07H[U8])): String =>
    match \exhaustive\ x
    | MP07G[U8] => "G"
    | MP07H[U8] => "H"
    end

  fun g[A](x: (MP07G[A] | MP07H[A])): String =>
    match \exhaustive\ x
    | MP07G[A] => "G"
    | MP07H[A] => "H"
    end

trait MP08E
  fun eq(that: MP08E box): Bool => this is that
  fun ne(that: MP08E box): Bool => not eq(that)
trait val MP08Default[T: MP08Default[T] val]
  fun eq(that: T): Bool => this is that
primitive MP08X is MP08E
primitive MP08Y is MP08E
primitive MP08Z is MP08Default[MP08Z]
primitive MP08W is MP08Default[MP08W]

class MP08Main
  let _out: _SyncOut
  new create(out: _SyncOut) =>
    _out = out
    f(MP08X); f(MP08Y); g(MP08Z); g(MP08W)
    h((MP08Z, true)); h((MP08W, false)); h((MP08W, true))

  fun ref f(x: (MP08X | MP08Y)) =>
    match \exhaustive\ x
    | MP08X => _out.push("match-exhaustive-primitives-with-provided-eq", "x")
    | MP08Y => _out.push("match-exhaustive-primitives-with-provided-eq", "y")
    end
  fun ref g(x: (MP08Z | MP08W)) =>
    match \exhaustive\ x
    | MP08Z => _out.push("match-exhaustive-primitives-with-provided-eq", "z")
    | MP08W => _out.push("match-exhaustive-primitives-with-provided-eq", "w")
    end
  fun ref h(x: ((MP08Z | MP08W), Bool)) =>
    match \exhaustive\ x
    | (MP08Z, _) => _out.push("match-exhaustive-primitives-with-provided-eq", "z_")
    | (MP08W, false) => _out.push("match-exhaustive-primitives-with-provided-eq", "wf")
    | (_, true) => _out.push("match-exhaustive-primitives-with-provided-eq", "_t")
    end

primitive MP08Run
  fun apply(out: _SyncOut) =>
    MP08Main(out)

class MP09A
primitive MP09N1
primitive MP09N2

primitive MP09P
  fun members[U: (U8 | Bool | MP09A ref)](u: U, n: (MP09N1 | MP09N2)): String =>
    match \exhaustive\ (u, n)
    | (let x: U8, MP09N1) => "u8 n1"
    | (true, _) => "true"
    | (let a: MP09A, let m: (MP09N1 | MP09N2)) => "a"
    | (let x: U8, MP09N2) => "u8 n2"
    | (false, MP09N1) => "false n1"
    | (false, MP09N2) => "false n2"
    end

  fun whole_and_members[U: (Bool | MP09A val)](u: U, n: (MP09N1 | MP09N2)): String =>
    match \exhaustive\ (n, u)
    | (MP09N1, let x: U) => "whole"
    | (MP09N2, true) => "true"
    | (MP09N2, false) => "false"
    | (MP09N2, let a: MP09A val) => "a"
    end

class MP09Viewed[U: (Bool | MP09A ref)]
  let _u: U

  new create(u: U) => _u = consume u

  fun apply(b: Bool): String =>
    match \exhaustive\ (_u, b)
    | (true, false) => "true false"
    | (false, false) => "false false"
    | (let a: MP09A box, false) => "a false"
    | (let x: Bool, true) => "bool true"
    | (let a: this->MP09A, true) => "a true"
    end

class MP09Main
  let _out: _SyncOut
  var _failed: Bool = false

  new create(out: _SyncOut) =>
    _out = out
    let a: MP09A val = recover MP09A end

    check("u8 n1", MP09P.members[U8](1, MP09N1))
    check("u8 n2", MP09P.members[U8](1, MP09N2))
    check("true", MP09P.members[Bool](true, MP09N2))
    check("false n1", MP09P.members[Bool](false, MP09N1))
    check("false n2", MP09P.members[Bool](false, MP09N2))
    check("a", MP09P.members[MP09A](MP09A, MP09N2))
    check("a", MP09P.members[(U8 | MP09A)](MP09A, MP09N1))
    check("u8 n2", MP09P.members[(U8 | MP09A)](U8(3), MP09N2))
    check("false n2", MP09P.members[(Bool | MP09A)](false, MP09N2))

    check("whole", MP09P.whole_and_members[Bool](true, MP09N1))
    check("true", MP09P.whole_and_members[Bool](true, MP09N2))
    check("false", MP09P.whole_and_members[Bool](false, MP09N2))
    check("whole", MP09P.whole_and_members[MP09A val](a, MP09N1))
    check("a", MP09P.whole_and_members[(Bool | MP09A val)](a, MP09N2))

    check("true false", MP09Viewed[Bool](true)(false))
    check("false false", MP09Viewed[Bool](false)(false))
    check("a false", MP09Viewed[MP09A](MP09A)(false))
    check("bool true", MP09Viewed[(Bool | MP09A)](true)(true))
    check("a true", MP09Viewed[(Bool | MP09A)](MP09A)(true))

    if not _failed then out.exit("match-exhaustive-tuple-with-type-parameter", 1) end

  fun ref check(expected: String, actual: String) =>
    if actual != expected then
      _failed = true
      _out.push("match-exhaustive-tuple-with-type-parameter", "expected " + expected + ", got " + actual)
    end

primitive MP09Run
  fun apply(out: _SyncOut) =>
    MP09Main(out)

class MP10Inner

type MP10Eph[X] is X^

primitive MP10P
  fun box_arrow[T: MP10Inner #send](x: T): Bool =>
    match consume x
    | let y: box->T^ => true
    end

  fun any_box_arrow[T: MP10Inner #any](x: T): Bool =>
    match consume x
    | let y: box->T^ => true
    end

  fun val_arrow[T: MP10Inner #send](x: T): Bool =>
    match consume x
    | let y: val->T^ => true
    end

  fun this_arrow[T: MP10Inner #share](x: T): Bool =>
    match consume x
    | let y: this->T^ => true
    end

  fun share_left[B: MP10Inner val, T: MP10Inner #send](x: (MP10Inner val | None))
    : Bool
  =>
    match x
    | let y: (B->T^ | None) => true
    end

  fun aliased[T: MP10Inner #send](x: T): Bool =>
    match consume x
    | let y: MP10Eph[T!] => true
    end

  fun plain[T: MP10Inner #send](x: T): Bool =>
    match consume x
    | let y: T => true
    end

  fun cast[T: MP10Inner #send](x: (T | None)): Bool =>
    try
      (consume x) as T^
      true
    else
      false
    end

primitive MP10Run
  fun apply(out: _SyncOut) =>
    var code: I32 = 0

    if MP10P.box_arrow[MP10Inner iso](recover MP10Inner end) then code = code or 1 end
    if MP10P.val_arrow[MP10Inner iso](recover MP10Inner end) then code = code or 2 end
    if MP10P.this_arrow[MP10Inner val](recover MP10Inner end) then code = code or 4 end
    if MP10P.share_left[MP10Inner val, MP10Inner iso](recover MP10Inner end) then
      code = code or 8
    end
    if MP10P.aliased[MP10Inner iso](recover MP10Inner end) then code = code or 16 end
    if MP10P.plain[MP10Inner iso](recover MP10Inner end) then code = code or 32 end
    if MP10P.cast[MP10Inner iso](recover MP10Inner end) then code = code or 64 end
    if MP10P.any_box_arrow[MP10Inner trn](recover MP10Inner end) then code = code or 128 end

    out.exit("match-generic-ephemeral-capture", code)

class MP11Counter
  var n: U64 = 42
trait MP11Same
  fun plain(x: (U8 | MP11Counter tag)): Bool =>
    match x | this => true else false end
  fun in_tuple(x: ((U8 | MP11Counter tag), U8)): Bool =>
    match x | (this, _) => true else false end
  fun from_val(x: (U8 | MP11Counter val)): Bool =>
    match x | this => true else false end
  fun eq(that: U8): Bool
class MP11Reads is MP11Same
  let _out: OutStream
  new create(out: OutStream) => _out = out
  fun eq(that: (U8 | MP11Counter ref)): Bool =>
    match that
    | let c: MP11Counter ref => c.n = 7; _out.print("wrote " + c.n.string())
    end
    true
primitive MP11Run
  fun apply(env: Env, out: _SyncOut) =>
    let r = MP11Reads(env.out)
    out.push("match-inherited-value-pattern-keeps-capabilities", r.plain(MP11Counter).string() + " " + r.plain(U8(1)).string())
    out.push("match-inherited-value-pattern-keeps-capabilities", r.in_tuple((MP11Counter, 1)).string() + " "
      + r.in_tuple((U8(1), 1)).string())
    out.push("match-inherited-value-pattern-keeps-capabilities", r.from_val(recover MP11Counter end).string() + " "
      + r.from_val(U8(1)).string())

interface MP12I
  fun f_mp12(): U8

class MP12K[A]
  fun ref f_mp12(): U8 => 1

class MP12D
  fun f_mp12(): U8 => 2

primitive MP12Run
  fun apply(out: _SyncOut) =>
    let k: MP12K[U8] tag = MP12K[U8]
    if (value(k) != 0) or (value(recover val MP12D end) != 2) then
      out.exit("match-interface-other-receiver-capability", 1); return
    end
    out.push("match-interface-other-receiver-capability", "ok")

  fun value(x: (MP12I val | MP12K[U8] tag | None)): U8 =>
    match x
    | let i: MP12I val => i.f_mp12()
    else
      0
    end

class MP13C

trait MP13T[X: #any*]

trait MP13HasOther
  fun other(): None

interface MP13Named
  fun name_mp13(): String

trait MP13Eph is MP13T[MP13C iso^]

class MP13IsEph is (MP13Eph & MP13HasOther)
  fun other(): None => None
  fun name_mp13(): String => "IsEph"

class MP13IsPlain is (MP13T[MP13C iso] & MP13HasOther)
  fun other(): None => None

primitive MP13Match
  fun pattern(x: (MP13T[MP13C iso] ref | MP13Eph ref | None)): String =>
    match x
    | let y: (MP13Eph ref & MP13Named ref) => y.name_mp13()
    else
      "none"
    end

  fun operand(x: ((MP13Eph ref & MP13HasOther ref) | None)): String =>
    match x
    | let y: MP13IsEph ref => "IsEph"
    else
      "none"
    end

  fun both(x: ((MP13T[MP13C iso] ref & MP13HasOther ref) | None)): String =>
    match x
    | let y: (MP13T[MP13C iso] ref & MP13HasOther ref) => "both"
    else
      "none"
    end

primitive MP13Run
  fun apply(out: _SyncOut) =>
    out.push("match-intersection-beside-ephemeral-type-arg", MP13Match.pattern(MP13IsEph))
    out.push("match-intersection-beside-ephemeral-type-arg", MP13Match.pattern(MP13IsPlain))
    out.push("match-intersection-beside-ephemeral-type-arg", MP13Match.operand(MP13IsEph))
    out.push("match-intersection-beside-ephemeral-type-arg", MP13Match.both(MP13IsPlain))
    out.push("match-intersection-beside-ephemeral-type-arg", MP13Match.both(None))

trait MP14T1
trait MP14T2
class MP14G is (MP14T1 & MP14T2)

primitive MP14P
  fun f[A](x: (A | None)): String =>
    match x
    | let g: MP14T1 tag => "T1"
    else
      "else"
    end

primitive MP14Run
  fun apply(out: _SyncOut) =>
    out.push("match-intersection-type-arg-capture",
      MP14P.f[(MP14T1 tag & MP14T2 tag)](MP14G))

class MP15N0
class MP15N1
class MP15N2
class MP15N3
class MP15N4
class MP15N5
class MP15N6
class MP15N7
type MP15E0 is (MP15N0 | MP15N1 | Array[MP15E0] | Array[MP15E1])
type MP15E1 is (MP15N2 | MP15N3 | Array[MP15E1] | Array[MP15E2])
type MP15E2 is (MP15N4 | MP15N5 | Array[MP15E2] | Array[MP15E3])
type MP15E3 is (MP15N6 | MP15N7 | Array[MP15E3] | Array[MP15E0])
class MP15G[T]
trait MP15Tr[T]
class MP15K[T] is MP15Tr[T]

class MP15W[T]
  fun f(x: (MP15G[Array[Array[T]]] box | None)): String =>
    match x
    | let g: MP15G[Array[Array[T]]] box => "G"
    | None => "None"
    end

  fun make(): String => f(MP15G[Array[Array[T]]])

  fun trait_f(x: (MP15Tr[T] box | None)): String =>
    match x
    | let t: MP15Tr[T] box => "Tr"
    | None => "None"
    end

  fun make_trait(): String => trait_f(MP15K[T])

  fun tuple_f(x: ((MP15G[Array[Array[T]]] box | None), Bool)): String =>
    match x
    | (let g: MP15G[Array[Array[T]]] box, true) => "G true"
    | (_, true) => "true"
    | (_, false) => "false"
    end

  fun make_tuple(): String => tuple_f((MP15G[Array[Array[T]]], true))

primitive MP15Run
  fun apply(out: _SyncOut) =>
    let w = MP15W[MP15E0]
    out.push("match-mutually-recursive-type-args", w.f(None))
    out.push("match-mutually-recursive-type-args", w.make())
    out.push("match-mutually-recursive-type-args", w.trait_f(None))
    out.push("match-mutually-recursive-type-args", w.make_trait())
    out.push("match-mutually-recursive-type-args", w.tuple_f((None, true)))
    out.push("match-mutually-recursive-type-args", w.make_tuple())

class MP16N0
class MP16N1
class MP16N2
class MP16N3
class MP16N4
class MP16N5
class MP16N6
class MP16N7
type MP16E0 is (MP16N0 | MP16N1 | Array[MP16E0] | Array[MP16E1])
type MP16E1 is (MP16N2 | MP16N3 | Array[MP16E1] | Array[MP16E2])
type MP16E2 is (MP16N4 | MP16N5 | Array[MP16E2] | Array[MP16E3])
type MP16E3 is (MP16N6 | MP16N7 | Array[MP16E3] | Array[MP16E0])
class val MP16A
class val MP16Box[T: Any val]
type MP16Six is
  (MP16A | MP16Box[(MP16A | MP16Box[(MP16A | MP16Box[(MP16A | MP16Box[(MP16A | MP16Box[(MP16A | MP16Box[MP16Six])])])])])])

class MP16X
trait MP16Tr[T]
class MP16K[T] is MP16Tr[T]
interface MP16Gives[T]
  fun give_mp16(): (T | None)
class MP16Giver[T] is MP16Gives[T]
  fun give_mp16(): (T | None) => None
trait MP16Pair[T: #any*, U]
class MP16KPair[T: #any*, U] is MP16Pair[T, U]

class MP16W[T]
  fun class_as_trait(x: (MP16K[Array[Array[T]]] box | None)): String =>
    match x
    | let t: MP16Tr[Array[Array[T]]] box => "K as Tr"
    else
      "else"
    end

  fun trait_as_class(x: (MP16Tr[Array[Array[T]]] box | None)): String =>
    match x
    | let k: MP16K[Array[Array[T]]] box => "Tr as K"
    else
      "else"
    end

  fun interface_as_itself(x: (MP16Gives[Array[Array[T]]] box | None)): String =>
    match x
    | let g: MP16Gives[Array[Array[T]]] box => "Gives"
    else
      "else"
    end

  fun class_as_interface(x: (MP16Giver[Array[Array[T]]] box | None)): String =>
    match x
    | let g: MP16Gives[Array[Array[T]]] box => "Giver as Gives"
    else
      "else"
    end

  fun eph_trait(x: (MP16Pair[MP16X iso^, Array[Array[T]]] box | None)): String =>
    match x
    | let p: MP16Pair[MP16X iso^, Array[Array[T]]] box => "Pair"
    | None => "None"
    end

  fun eph_class(x: (MP16KPair[MP16X iso^, Array[Array[T]]] box | None)): String =>
    match x
    | let p: MP16KPair[MP16X iso^, Array[Array[T]]] box => "KPair"
    else
      "else"
    end

  fun eph_class_as_trait(x: (MP16KPair[MP16X iso^, Array[Array[T]]] box | None))
    : String
  =>
    match x
    | let p: MP16Pair[MP16X iso^, Array[Array[T]]] box => "KPair as Pair"
    else
      "else"
    end

  fun run(out: _SyncOut) =>
    out.push("match-mutually-recursive-type-args-provided-trait", class_as_trait(MP16K[Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", trait_as_class(MP16K[Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", interface_as_itself(MP16Giver[Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", class_as_interface(MP16Giver[Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", eph_trait(MP16KPair[MP16X iso^, Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", eph_trait(None))
    out.push("match-mutually-recursive-type-args-provided-trait", eph_class(MP16KPair[MP16X iso^, Array[Array[T]]]))
    out.push("match-mutually-recursive-type-args-provided-trait", eph_class_as_trait(MP16KPair[MP16X iso^, Array[Array[T]]]))

primitive MP16P
  fun nested[T: Any val](x: (MP16K[T] | None)): String =>
    match x
    | let t: MP16Tr[T] => "K as Tr"
    | None => "None"
    end

primitive MP16Run
  fun apply(out: _SyncOut) =>
    MP16W[U8].run(out)
    MP16W[MP16E0].run(out)
    out.push("match-mutually-recursive-type-args-provided-trait", MP16P.nested[MP16Six](MP16K[MP16Six]))
    out.push("match-mutually-recursive-type-args-provided-trait", MP16P.nested[MP16Six](None))

trait val MP17Tr
  fun name(): String
primitive MP17P
  fun eq(that: MP17Tr val): Bool => this is that
  fun ne(that: MP17Tr val): Bool => not eq(that)
class val MP17Q is MP17Tr
  let s: String
  new val create(s': String) => s = s'
  fun name(): String => s

class MP17Main
  let _out: _SyncOut
  new create(out: _SyncOut) =>
    _out = out
    f(MP17Q("fine"))
    f(MP17P)

  fun ref f(x: (MP17P | MP17Tr val)) =>
    match x
    | MP17P => _out.push("match-primitive-whose-eq-does-not-take-it", "p")
    | let q: MP17Tr val => _out.push("match-primitive-whose-eq-does-not-take-it", q.name())
    end

primitive MP17Run
  fun apply(out: _SyncOut) =>
    MP17Main(out)

type MP18J is (None | Array[MP18J])
type MP18Q[X] is (X | Array[MP18Q[X]] ref)
type MP18Left[X] is (MP18Box[X] ref | MP18Cons[MP18Right[X]] ref)
type MP18Right[X] is (MP18Box[X] ref | MP18Cons[MP18Left[X]] ref)

trait MP18T[A]
class MP18C
class MP18Box[A]
class MP18Cons[A]
class MP18K[A] is MP18T[MP18Q[A]]

primitive MP18Run
  fun apply(out: _SyncOut) =>
    let checks =
      [ as Bool:
        union(MP18Box[MP18J]) == 1
        union(MP18Box[U8]) == 2
        generic[MP18J](MP18Box[MP18J])
        not generic[U8](MP18Box[U8])
        param_in_pattern[None](MP18Box[(None | U8)])
        not param_in_pattern[None](MP18Box[MP18J])
        provided[MP18C val](MP18K[MP18C val])
        not provided[U8](MP18K[U8])
        alias_chain[U8](MP18Cons[MP18Left[U8]])
        not alias_chain[U16](MP18Cons[MP18Left[U16]])
      ]

    for (i, ok) in checks.pairs() do
      if not ok then
        out.exit("match-recursive-alias-type-args", I32.from[USize](i + 1))
        return
      end
    end
    out.push("match-recursive-alias-type-args", "ok")

  fun union(b: (MP18Box[U8] | MP18Box[MP18J])): U8 =>
    match b
    | let x: MP18Box[MP18J] => 1
    | let x: MP18Box[U8] => 2
    end

  fun generic[X](b: MP18Box[X]): Bool =>
    match b
    | let x: MP18Box[MP18J] => true
    else
      false
    end

  fun param_in_pattern[A](b: (MP18Box[MP18J] | MP18Box[(None | U8)])): Bool =>
    match b
    | let x: MP18Box[(A | U8)] => true
    else
      false
    end

  fun provided[A](k: (MP18K[A] | None)): Bool =>
    match k
    | let x: MP18T[MP18Q[MP18C val]] => true
    else
      false
    end

  fun alias_chain[X: Any val](a: MP18Cons[MP18Left[X]]): Bool =>
    match a
    | let x: MP18Cons[MP18Left[U8]] => true
    else
      false
    end

primitive MP19Run
  fun apply(env: Env, out: _SyncOut) =>
    match U32(1)
    | (env; U32(1)) => out.push("match-sequence-pattern-element-without-eq", "matched")
    else
      out.push("match-sequence-pattern-element-without-eq", "no match")
    end

primitive MP20PickInTuple
  fun apply(out: _SyncOut, b: Bool): U32 =>
    match \exhaustive\ (b, U32(1))
    | (out.push("match-sequence-pattern-exhaustive-bool", "tuple: true case"); true, let x: U32) => x
    | (out.push("match-sequence-pattern-exhaustive-bool", "tuple: false case"); false, let x: U32) => x + 1
    end

primitive MP20Pick
  fun apply(out: _SyncOut, b: Bool): U32 =>
    match \exhaustive\ b
    | (out.push("match-sequence-pattern-exhaustive-bool", "plain: true case"); true) => 1
    | (out.push("match-sequence-pattern-exhaustive-bool", "plain: false case"); false) => 2
    end

primitive MP20Run
  fun apply(out: _SyncOut) =>
    out.push("match-sequence-pattern-exhaustive-bool", MP20PickInTuple(out, true).string())
    out.push("match-sequence-pattern-exhaustive-bool", MP20PickInTuple(out, false).string())
    out.push("match-sequence-pattern-exhaustive-bool", MP20Pick(out, true).string())
    out.push("match-sequence-pattern-exhaustive-bool", MP20Pick(out, false).string())

primitive _MP21Side
  fun apply(out: _SyncOut) => out.push("match-sequence-pattern-static", "side: called")

primitive MP21Same
  fun apply[A: Equatable[A] val](out: _SyncOut, a: A, b: A): String =>
    match a
    | (out.push("match-sequence-pattern-static", "generic: first element"); b) => "generic: matched"
    else
      "generic: no match"
    end

primitive MP21Run
  fun apply(env: Env, out: _SyncOut) =>
    match U32(1)
    | (out.push("match-sequence-pattern-static", "whole: first element"); U32(1)) =>
      out.push("match-sequence-pattern-static", "whole: matched")
    else
      out.push("match-sequence-pattern-static", "whole: no match")
    end

    match (U32(1), U32(2))
    | (U32(1); U32(99), U32(2)) =>
      out.push("match-sequence-pattern-static", "last element: matched")
    else
      out.push("match-sequence-pattern-static", "last element: no match")
    end

    match (U32(1), U32(2))
    | (out.push("match-sequence-pattern-static", "element: first element"); U32(1), U32(2)) =>
      out.push("match-sequence-pattern-static", "element: matched")
    else
      out.push("match-sequence-pattern-static", "element: no match")
    end

    match (U32(1), U32(2))
    | (None; U32(1), U32(2)) =>
      out.push("match-sequence-pattern-static", "other type first: matched")
    else
      out.push("match-sequence-pattern-static", "other type first: no match")
    end

    match (U32(1), U32(2))
    | (let y: U32 = 42; out.push("match-sequence-pattern-static", "let: " + y.string()); U32(1), U32(2)) =>
      None
    else
      out.push("match-sequence-pattern-static", "let: no match")
    end

    match (U32(1), U32(2))
    | (let k: U32 = 5; out.push("match-sequence-pattern-static", "guard: " + k.string()); U32(1), U32(2))
      if env.args.size() > 0
    =>
      None
    else
      out.push("match-sequence-pattern-static", "guard: no match")
    end

    match U32(1)
    | (out.push("match-sequence-pattern-static", "literal: first element"); 1) =>
      out.push("match-sequence-pattern-static", "literal: matched")
    else
      out.push("match-sequence-pattern-static", "literal: no match")
    end

    match (U32(1), U32(2))
    | (out.push("match-sequence-pattern-static", "literals: first element"); 1, 2) =>
      out.push("match-sequence-pattern-static", "literals: matched")
    else
      out.push("match-sequence-pattern-static", "literals: no match")
    end

    match "x"
    | (env; "x") => out.push("match-sequence-pattern-static", "string: matched")
    else
      out.push("match-sequence-pattern-static", "string: no match")
    end

    match (U32(1), U32(2))
    | ((out.push("match-sequence-pattern-static", "nested: first element"); U32(1)), U32(2)) =>
      out.push("match-sequence-pattern-static", "nested: matched")
    else
      out.push("match-sequence-pattern-static", "nested: no match")
    end

    match (U32(1), U32(2))
    | (out.push("match-sequence-pattern-static", "order: first"); U32(1),
      (out.push("match-sequence-pattern-static", "order: second"); U32(2))) =>
      out.push("match-sequence-pattern-static", "order: matched")
    else
      out.push("match-sequence-pattern-static", "order: no match")
    end

    match (U32(1), U32(2))
    | (U32(5), (out.push("match-sequence-pattern-static", "stop: second element"); U32(2))) =>
      out.push("match-sequence-pattern-static", "stop: matched")
    else
      out.push("match-sequence-pattern-static", "stop: no match")
    end

    out.push("match-sequence-pattern-static", MP21Same[String](out, "x", "x"))
    out.push("match-sequence-pattern-static", MP21Same[U32](out, 1, 2))

    match U32(1)
    | (_MP21Side(out); U32(1)) => out.push("match-sequence-pattern-static", "side: matched")
    else
      out.push("match-sequence-pattern-static", "side: no match")
    end

type MP22Pair is (U64, Bool)
type MP22Named is (String, Bool)
type MP22Deep is ((U64, Bool), U8)

class MP22Eq
  fun eq(that: (U64, Bool)): Bool => that._1 == 7

primitive MP22P
  fun capture[A: Any val](x: A): String =>
    match x
    | let p: MP22Pair => "pair " + p._1.string() + " " + p._2.string()
    | let p: MP22Named => "named " + p._1 + " " + p._2.string()
    | let p: MP22Deep => "deep " + p._1._1.string() + " " + p._2.string()
    else "else"
    end

  fun value[A: Any val](x: A, e: MP22Eq): String =>
    match x
    | e => "eq"
    else "else"
    end

  fun inner[A: Any val](x: (U8, A)): String =>
    match x
    | (let a: U8, let p: MP22Pair) => a.string() + " " + p._1.string()
    else "else"
    end

primitive MP22Run
  fun apply(out: _SyncOut) =>
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[((U64 | None), Bool)]((U64(7), true)))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[((U64 | None), Bool)]((None, true)))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[((U64 | String), Bool)](("a", false)))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[(((U64 | None), Bool), (U8 | None))](((8, true), U8(9))))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[(((U64 | None), Bool), (U8 | None))](((8, true), None)))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.capture[(U64, Bool)]((10, true)))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.value[((U64 | None), Bool)]((U64(7), true), MP22Eq))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.value[((U64 | None), Bool)]((U64(8), true), MP22Eq))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.value[((U64 | None), Bool)]((None, true), MP22Eq))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.inner[((U64 | None), Bool)]((1, (U64(2), true))))
    out.push("match-tuple-type-argument-in-another-layout", MP22P.inner[((U64 | None), Bool)]((1, (None, true))))

class val MP23Probe
  fun eq(that: ((U64, Bool) | (None, Bool))): Bool =>
    match that
    | (let n: U64, let b: Bool) => (n == 7) and b
    | (None, let b: Bool) => not b
    end

primitive MP23Run
  fun apply(out: _SyncOut) =>
    let number: ((U64 | None), Bool) = (U64(7), true)
    let none: ((U64 | None), Bool) = (None, false)
    out.exit("match-tuple-type-argument-needing-layout-change",
      capture[((U64 | None), Bool)](number) +
      capture[((U64 | None), Bool)](none) +
      value[((U64 | None), Bool)](number, MP23Probe, 100) +
      value[((U64 | None), Bool)](none, MP23Probe, 50))

  fun capture[A: Any val](x: A): I32 =>
    match x
    | let p: ((U64, Bool) | (None, Bool)) =>
      match p
      | (let n: U64, true) => n.i32()
      | (None, false) => 20
      else 0
      end
    else 0
    end

  fun value[A: Any val](x: A, k: MP23Probe, code: I32): I32 =>
    match x
    | k => code
    else 0
    end

class MP24C

primitive MP24P
  fun named[A: (#alias | MP24C val)](x: (A! | None)): String =>
    match x
    | let c: MP24C tag => "C"
    | let n: None tag => "None"
    else
      "else"
    end

  fun set[A: #share](x: (MP24C val | None)): String =>
    match x
    | let a: A => "A"
    | None => "None"
    else
      "else"
    end

primitive MP24Run
  fun apply(out: _SyncOut) =>
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.named[MP24C ref](MP24C))
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.named[MP24C val](recover MP24C end))
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.named[MP24C tag](MP24C))
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.named[U8](1))
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.set[MP24C val](recover MP24C end))
    out.push("match-type-parameter-with-only-a-capability-set",
      MP24P.set[MP24C tag](recover MP24C end))
    out.push("match-type-parameter-with-only-a-capability-set", MP24P.set[U8](recover MP24C end))

trait MP25T1
trait MP25T2
class MP25C is (MP25T1 & MP25T2)

primitive MP25SameClass
  fun apply(s: String ref): Bool =>
    match s
    | let x: (String ref | String val) => x is s
    end

primitive MP25TraitMember
  fun apply(c: MP25C ref): Bool =>
    match c
    | let x: (MP25T1 box | MP25T2 val) => x is c
    end

primitive MP25Cast
  fun apply(v: (String ref | U8)): Bool =>
    try
      let x = v as (String ref | String val)
      match v
      | let s: String ref => x is s
      else
        false
      end
    else
      v is U8(0)
    end

primitive MP25TupleElement
  fun apply(t: (String ref, U8)): Bool =>
    match t
    | (let a: (String ref | String val), let b: U8) => (a is t._1) and (b == 7)
    end

primitive MP25EachAlternative
  fun apply(v: (MP25C ref | U8)): U8 =>
    match v
    | let x: (MP25T1 box | MP25T2 val) => 1
    else
      2
    end

primitive MP25GenericOperand
  fun apply[T: Any val](v: (MP25C ref | T)): String =>
    match v
    | let x: (MP25T1 box | MP25T2 val) => "yes"
    else
      "no"
    end

class MP25Foo
class MP25Bar
class \nosupertype\ MP25NoSup
type MP25FooVal is (MP25Foo val | MP25NoSup)
type MP25FooRef is (MP25Foo ref | MP25NoSup)

primitive MP25TypeParameterMember
  fun apply[T: (MP25Foo ref | MP25NoSup)](v: Any val): String =>
    match v
    | let x: (T | MP25FooVal) => (x is v).string()
    else
      "no"
    end

trait MP25T3[A]
class MP25G[A] is (MP25T1 & MP25T3[A])

primitive MP25TypeArgument
  fun apply[A](v: MP25T1 ref): String =>
    match v
    | let x: (MP25G[A] val | MP25T3[A] ref) => (x is v).string()
    else
      "no"
    end

primitive MP25EphemeralMember
  fun apply(v: (MP25C ref | U8)): String =>
    match v
    | let x: (MP25T1 box | MP25T2 iso) => (x is v).string()
    else
      "no"
    end

class MP25OnlyT1 is MP25T1
class MP25OnlyT2 is MP25T2
type MP25Alias1 is (MP25OnlyT1 val | MP25T2 ref)
type MP25Alias2 is (MP25OnlyT2 val | MP25T1 ref)
type MP25Alias1Of[A] is (MP25G[A] val | MP25T2 ref)

// Each alias holds the type that covers a type of the other.
primitive MP25AliasesCoverEachOther
  fun written(v: Any ref): String =>
    try
      let x = v as (MP25Alias1 | MP25Alias2)
      (x is v).string()
    else
      "no"
    end

  fun generic[A](v: Any ref): String =>
    try
      let x = v as (MP25Alias1Of[A] | MP25Alias2)
      "yes"
    else
      "no"
    end

primitive MP25Run
  fun apply(out: _SyncOut) =>
    var code: I32 = 0
    let s = String

    if MP25SameClass(s) then code = code or 1 end
    if MP25TraitMember(MP25C) then code = code or 2 end
    if MP25Cast(s) and MP25Cast(U8(0)) then code = code or 4 end
    if MP25TupleElement((s, 7)) then code = code or 8 end
    if (MP25EachAlternative(MP25C) == 1) and (MP25EachAlternative(U8(3)) == 2) then
      code = code or 16
    end

    out.exit("match-union-member-coverage", code)

    let foo: Any val = recover val MP25Foo end
    let bar: Any val = recover val MP25Bar end
    out.push("match-union-member-coverage", "generic operand: " +
      MP25GenericOperand[U8](MP25C) + " " +
      MP25GenericOperand[U8](U8(3)) + " " +
      MP25GenericOperand[(MP25C val | U8)](recover val MP25C end) + " " +
      MP25GenericOperand[(U8, U8)]((3, 4)))
    out.push("match-union-member-coverage", "type parameter member: " +
      MP25TypeParameterMember[MP25Foo ref](foo) + " " +
      MP25TypeParameterMember[MP25FooRef](foo) + " " +
      MP25TypeParameterMember[MP25Foo ref](bar) + " " +
      MP25TypeParameterMember[MP25FooRef](bar))
    out.push("match-union-member-coverage", "type argument: " +
      MP25TypeArgument[U8](MP25G[U8]) + " " +
      MP25TypeArgument[U8](MP25G[U16]) + " " +
      MP25TypeArgument[U8](MP25C))
    out.push("match-union-member-coverage", "ephemeral member: " +
      MP25EphemeralMember(MP25C) + " " +
      MP25EphemeralMember(U8(3)))
    out.push("match-union-member-coverage", "aliases cover each other: " +
      MP25AliasesCoverEachOther.written(MP25OnlyT1) + " " +
      MP25AliasesCoverEachOther.written(MP25OnlyT2) + " " +
      MP25AliasesCoverEachOther.written(MP25Foo) + " " +
      MP25AliasesCoverEachOther.generic[U8](MP25OnlyT1) +
      " " +
      MP25AliasesCoverEachOther.generic[U8](MP25Foo))

type MP26Member is ((U64, Bool) | (String, Bool))

primitive MP26Capture
  fun apply[A: Any val](t: A): (MP26Member | None) =>
    match t
    | let p: MP26Member => p
    end

  fun element[A: Any val](t: (U8, A)): (MP26Member | None) =>
    match t
    | (let n: U8, let p: MP26Member) => p
    end

class MP26Main
  let _out: _SyncOut

  new create(out: _SyncOut) =>
    _out = out
    let number: ((U64 | String), Bool) = (U64(7), true)
    let string: ((U64 | String), Bool) = ("seven", false)
    show(MP26Capture[((U64 | String), Bool)](number))
    show(MP26Capture[((U64 | String), Bool)](string))
    show(MP26Capture.element[((U64 | String), Bool)]((1, number)))
    show(MP26Capture.element[((U64 | String), Bool)]((1, string)))

  fun ref show(m: (MP26Member | None)) =>
    match m
    | let p: MP26Member =>
      (let x, let b) = p
      let text = match x | let n: U64 => n.string() | let s: String => s end
      _out.push("match-union-of-tuples-captured-in-another-layout", text + " " + b.string())
    | None => _out.push("match-union-of-tuples-captured-in-another-layout", "None")
    end

primitive MP26Run
  fun apply(out: _SyncOut) =>
    MP26Main(out)

type MP27MyI is I32
type MP27MyB is Bool
type MP27MyF is F64

primitive MP27Patterns
  fun signed(): MP27MyI => -3
  fun yes(): MP27MyB => true
  fun half(): MP27MyF => 0.5

primitive MP27Run
  fun apply(out: _SyncOut) =>
    out.push("match-value-pattern-alias-type", check(-3) + " " + check(3))
    let b: MP27MyB = false
    out.push("match-value-pattern-alias-type",
      match b
      | MP27Patterns.yes() => "yes"
      else "no"
      end)
    let f: MP27MyF = 0.5
    out.push("match-value-pattern-alias-type",
      match f
      | MP27Patterns.half() => "half"
      else "other"
      end)

  fun check(x: MP27MyI): String =>
    match x
    | MP27Patterns.signed() => "minus three"
    else "other"
    end

interface MP28J[A]
  fun next_mp28(): MP28J[Array[A]]

interface MP28I[A]
  fun next_mp28(): MP28I[Array[A]]

class MP28C[A] is (MP28J[A] & MP28I[A])
  fun next_mp28(): MP28C[Array[A]] => MP28C[Array[A]]

primitive MP28One
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | let x: P => "yes"
    else "no" end

primitive MP28First
  fun apply[T: Any val, P: Any val, S: Any val, Q: Any val](t: T, s: S): String
  =>
    match (t, s)
    | (let x: P, let y: Q) => "yes"
    else "no" end

primitive MP28Second
  fun apply[T: Any val, P: Any val, S: Any val, Q: Any val](t: T, s: S): String
  =>
    match (s, t)
    | (let y: Q, let x: P) => "yes"
    else "no" end

primitive MP28Run
  fun apply(out: _SyncOut) =>
    let c: MP28C[U8] val = recover MP28C[U8] end
    out.push("match-with-undecided-check-that-decides-nothing", "object: " + MP28One[MP28J[U8] val, MP28I[U8] val](c))
    out.push("match-with-undecided-check-that-decides-nothing", "undecided part first: " +
      MP28First[(MP28J[U8] val, U8), (MP28I[U8] val, U8), U32, U16]((c, 1), 3))
    out.push("match-with-undecided-check-that-decides-nothing", "undecided part second: " +
      MP28Second[(MP28J[U8] val, U8), (MP28I[U8] val, U8), U32, U16]((c, 1), 3))

interface val MP29Eq
  fun apply_mp29(): U64
  fun eq(other: MP29Eq box): Bool => apply_mp29() == other.apply_mp29()

class val MP29Box42
  fun apply_mp29(): U64 => 42
  fun eq(other: MP29Eq box): Bool => apply_mp29() == other.apply_mp29()

primitive MP29Run
  fun apply(out: _SyncOut) =>
    let target: MP29Eq = MP29Box42
    let probe: MP29Eq = MP29Box42

    match target
    | probe => None
    else out.exit("pattern-match-interface-with-eq", 1); return
    end
    out.push("pattern-match-interface-with-eq", "ok")

class MP30A
  var n: U64 = 5
  new iso create() => None

class MP30B
  var n: U64 = 6
  new iso create() => None

class MP30C
  new iso create() => None

primitive MP30Run
  fun f[T: MP30A iso](x: T): U64 =>
    let y = consume val x
    match \exhaustive\ consume y
    | let a: MP30A val => a.n
    end

  fun g[T: (MP30A iso | None)](x: T): U64 =>
    let y = consume tag x
    match \exhaustive\ consume y
    | let a: MP30A tag => 1
    | let n: None tag => 2
    end

  fun h[T: (MP30B iso | None)](x: (T | None)): String =>
    match consume x
    | let y: T =>
      match consume y
      | let b: MP30B => "T is B " + b.n.string()
      | None => "T is None"
      end
    | None => "None"
    end

  fun i[T: (MP30C ref | String val)](x: (MP30C iso | String val)): String =>
    match consume x
    | let y: iso->T => "matched"
    else
      "no match"
    end

  fun apply(out: _SyncOut) =>
    out.push("typeparam-cap-exhaustive-match", f[MP30A iso](MP30A).string())
    out.push("typeparam-cap-exhaustive-match", g[MP30A iso](MP30A).string())
    out.push("typeparam-cap-exhaustive-match", g[None](None).string())
    out.push("typeparam-cap-exhaustive-match", h[MP30B iso](MP30B))
    out.push("typeparam-cap-exhaustive-match", h[MP30B iso](None))
    out.push("typeparam-cap-exhaustive-match", h[None](None))
    out.push("typeparam-cap-exhaustive-match", h[(MP30B iso | None)](MP30B))
    out.push("typeparam-cap-exhaustive-match", h[(MP30B iso | None)](None))
    out.push("typeparam-cap-exhaustive-match", i[MP30C ref](MP30C))
    out.push("typeparam-cap-exhaustive-match", i[MP30C ref]("s"))
    out.push("typeparam-cap-exhaustive-match", i[String val](MP30C))
    out.push("typeparam-cap-exhaustive-match", i[String val]("s"))

class MP31A
  var n: U64 = 0
  fun ref set(v: U64) => n = v

class MP31B

type MP31Pair is (MP31A iso, None)

class MP31H[X: MP31A ref]
  var x: X
  new create(x': X) => x = consume x'
  fun box matched(): Bool => MP31ConsumeTag[this->X](x)

primitive MP31ConsumeTag
  fun apply[T: Any #any](x: T): Bool =>
    let y = consume tag x
    MP31Opaque[T tag](consume y)

primitive MP31Opaque
  fun apply[T](x: T): Bool =>
    match x
    | let u: (MP31A tag | MP31B tag) => true
    | (let a: MP31A tag, let n: None tag) => true
    else
      false
    end

primitive MP31Run
  fun apply(out: _SyncOut) =>
    var count: USize = 0
    if MP31ConsumeTag[MP31A iso](recover iso MP31A end) then count = count + 1 end
    if MP31ConsumeTag[(MP31A iso | MP31B iso)](recover iso MP31A end) then count = count + 1 end
    if MP31ConsumeTag[(MP31A iso, None)]((recover iso MP31A end, None)) then
      count = count + 1
    end
    if MP31ConsumeTag[MP31Pair]((recover iso MP31A end, None)) then count = count + 1 end
    if MP31H[MP31A ref](MP31A).matched() then count = count + 1 end
    out.push("typeparam-consume-tag-unconstrained-match", count.string())

interface MP32J[A]
  fun next_mp32(): MP32J[Array[A]]

interface MP32I[A]
  fun next_mp32(): MP32I[Array[A]]

class MP32C[A] is (MP32J[A] & MP32I[A])
  fun next_mp32(): MP32C[Array[A]] => MP32C[Array[A]]

primitive MP32F
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | let x: P => "yes"
    else "no" end

primitive MP32Run
  fun apply(out: _SyncOut) =>
    let c: MP32C[U8] val = recover MP32C[U8] end
    out.push("undecided-match-of-unboxed-tuple", MP32F[(MP32J[U8] val, U8), (MP32I[U8] val, U8)]((c, U8(1))))

interface MP33J[A]
  fun next_mp33(): MP33J[Array[A]]

interface MP33I[A]
  fun next_mp33(): MP33I[Array[A]]

class MP33C[A] is (MP33J[A] & MP33I[A])
  fun next_mp33(): MP33C[Array[A]] => MP33C[Array[A]]

class val MP33Pattern[P: Any val]
  new val create() => None
  fun eq(that: P): Bool => true

primitive MP33F
  fun apply[T: Any val, P: Any val](t: T): String =>
    match t
    | MP33Pattern[P] => "yes"
    else "no" end

primitive MP33Run
  fun apply(out: _SyncOut) =>
    let c: MP33C[U8] val = recover MP33C[U8] end
    out.push("undecided-match-of-unboxed-tuple-against-value", MP33F[(MP33J[U8] val, U8), (MP33I[U8] val, U8)]((c, U8(1))))

class MP35C
class MP35D

primitive MP35Run
  fun apply(out: _SyncOut) =>
    let name = "typeparam-that-can-be-tuple-out-of-any-iso"
    out.push(name, "union operand, tuple: " +
      union_operand[
        (MP35C iso, MP35C iso),
        ((MP35C iso, MP35C iso) | MP35D iso)](
          (recover MP35C end, recover MP35C end)))
    out.push(name, "union operand, class: " +
      union_operand[
        (MP35C iso, MP35C iso),
        ((MP35C iso, MP35C iso) | MP35D iso)](recover MP35D end))

  fun union_operand[T: Any iso, A: (T | MP35D iso)](x: A): String =>
    match consume x
    | let _: T => "matched"
    else "no match" end

class val MP37C is Equatable[MP37C]
  let s: String

  new val create(s': String) =>
    s = s'

  fun eq(that: MP37C box): Bool =>
    s == that.s

primitive MP37P
  fun number(x: (U8, U8)): String =>
    match x
    | (let m: U8, m) => "same " + m.string()
    else "different"
    end

  fun in_union(x: ((U8 | String), (U8 | String))): String =>
    match x
    | (let m: U8, m) => "same " + m.string()
    | (let m: String, m) => "same " + m
    else "different"
    end

  fun in_any(x: Any val): String =>
    match x
    | (let m: MP37C, m) => "same " + m.s
    | ((let m: U8, let c: MP37C), (m, c)) => "same " + m.string() + c.s
    else "different"
    end

  fun in_lambda(x: (MP37C, MP37C)): String =>
    match x
    | (let m: MP37C, ({(): MP37C => m })()) => "same " + m.s
    else "different"
    end

  fun in_object(x: (MP37C, MP37C)): String =>
    match x
    | (let m: MP37C, (object
        let c: MP37C = m
        fun apply(): MP37C => c
      end)()) => "same " + m.s
    else "different"
    end

  fun in_generic[A: (U8 | String)](x: (A, U8)): String =>
    match x
    | (let m: U8, m) => "same " + m.string()
    else "different"
    end

primitive MP37Run
  fun apply(out: _SyncOut) =>
    let name = "capture-used-later-in-its-pattern"
    let a = MP37C("a")
    let a' = MP37C("a")
    let b = MP37C("b")
    out.push(name, "number: " + MP37P.number((7, 7)))
    out.push(name, "number: " + MP37P.number((7, 8)))
    out.push(name, "union: " + MP37P.in_union((U8(7), U8(7))))
    out.push(name, "union: " + MP37P.in_union(("x", "x")))
    out.push(name, "union: " + MP37P.in_union((U8(7), "x")))
    out.push(name, "any: " + MP37P.in_any((a, a')))
    out.push(name, "any: " + MP37P.in_any((a, b)))
    out.push(name, "any: " + MP37P.in_any(((U8(7), a), (U8(7), a'))))
    out.push(name, "any: " + MP37P.in_any(((U8(7), a), (U8(7), b))))
    out.push(name, "lambda: " + MP37P.in_lambda((a, a')))
    out.push(name, "lambda: " + MP37P.in_lambda((a, b)))
    out.push(name, "object: " + MP37P.in_object((a, a')))
    out.push(name, "object: " + MP37P.in_object((a, b)))
    out.push(name, "generic: " + MP37P.in_generic[U8]((7, 7)))
    out.push(name, "generic: " + MP37P.in_generic[U8]((7, 8)))
    out.push(name, "generic: " + MP37P.in_generic[String](("x", 7)))

type MP38E is (String | U8)

trait MP38T1
trait MP38T2
class MP38C is (MP38T1 & MP38T2)

type MP38N is (MP38C ref | U8)

primitive MP38P
  fun first(x: (MP38E, MP38E, MP38E, MP38E, MP38E, MP38E, MP38E, MP38E, MP38E)):
    String
  =>
    match \exhaustive\ x
    | (let s: String, _, _, _, _, _, _, _, _) => s
    | (let n: U8, _, _, _, _, _, _, _, _) => n.string()
    end

  fun one_after_the_other(
    x: (Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool, Bool)): String
  =>
    match \exhaustive\ x
    | (true, _, _, _, _, _, _, _, _, _) => "first"
    | (_, _, _, _, _, _, _, _, _, true) => "last"
    | (_, _, _, _, true, _, _, _, _, _) => "middle"
    | (false, _, _, _, false, _, _, _, _, false) => "none"
    end

  fun nested[A: (String | U8)](
    x: (Bool, (A, A, A, A, A, A, A, A, A, A))): String
  =>
    match \exhaustive\ x
    | (_, (_, _, _, _, _, _, _, _, _, let s: String)) => s
    | (true, (_, _, _, _, _, _, _, _, _, let n: U8)) => "true " + n.string()
    | (false, (_, _, _, _, _, _, _, _, _, let n: U8)) => "false " + n.string()
    end

  fun whole(
    x: ((MP38N, MP38N, MP38N, MP38N, MP38N, MP38N, MP38N, MP38N), U8)): String
  =>
    match x
    | let y: (((Any box, Any box, Any box, Any box, Any box, Any box, Any box,
      MP38T1 box), U8) | ((Any box, Any box, Any box, Any box, Any box, Any box,
      Any box, MP38T2 iso), U8) | U8)
    =>
      match y
      | (_, let n: U8) => "object " + n.string()
      else
        "another"
      end
    else
      "number"
    end

primitive MP38Run
  fun apply(out: _SyncOut) =>
    let name = "match-tuple-with-many-unions"
    let n: U8 = 1
    out.push(name, "first: " + MP38P.first(("a", n, n, n, n, n, n, n, "b")))
    out.push(name, "first: " + MP38P.first((2, "a", n, n, n, n, n, n, "b")))
    let f = false
    let t = true
    out.push(name, "one: " +
      MP38P.one_after_the_other((t, f, f, f, t, f, f, f, f, t)))
    out.push(name, "one: " +
      MP38P.one_after_the_other((f, t, f, f, t, f, f, f, f, t)))
    out.push(name, "one: " +
      MP38P.one_after_the_other((f, t, f, f, t, f, f, f, f, f)))
    out.push(name, "one: " +
      MP38P.one_after_the_other((f, t, t, t, f, t, t, t, t, f)))
    out.push(name, "nested: " +
      MP38P.nested[U8]((true, (n, n, n, n, n, n, n, n, n, 3))))
    out.push(name, "nested: " +
      MP38P.nested[U8]((false, (n, n, n, n, n, n, n, n, n, 4))))
    let s = "s"
    out.push(name, "nested: " +
      MP38P.nested[String]((true, (s, s, s, s, s, s, s, s, s, "last"))))
    let c: MP38C ref = MP38C
    out.push(name, "whole: " + MP38P.whole(((n, c, n, n, n, n, n, c), 5)))
    out.push(name, "whole: " + MP38P.whole(((c, c, n, n, n, n, n, n), 5)))

primitive MP39K[A]
  fun eq(that: MP39K[this->A] box): Bool => this is that

primitive MP39S[A]
  fun eq(that: MP39S[U8] box): Bool iftype A <: U8 => this is that
  fun eq(that: MP39S[A] box): Bool => this is that

class MP39Holder[A]
  let k: MP39K[A] box = MP39K[A]

  fun field(x: (MP39K[A] box | None)): String =>
    match x
    | k => "field"
    else
      "else"
    end

primitive MP39P
  fun in_union(
    k: (MP39K[String box] val | MP39K[String box] ref),
    x: (MP39K[String box] val | String)): String
  =>
    match \exhaustive\ x
    | k => "union"
    | let s: String => s
    end

  fun in_holder[H: MP39Holder[String] #read](
    h: H,
    x: (MP39K[String] val | String)): String
  =>
    match \exhaustive\ x
    | h.k => "holder"
    | let s: String => s
    end

  fun specialized[A](x: (MP39S[A] | String)): String =>
    match \exhaustive\ x
    | MP39S[A] => "specialized"
    | let s: String => s
    end

primitive MP39Run
  fun apply(out: _SyncOut) =>
    let name = "match-primitive-whose-eq-depends-on-this"
    let k = MP39K[String box]
    out.push(name, MP39P.in_union(k, k))
    out.push(name, MP39P.in_union(k, "string"))
    let h: MP39Holder[String] val = recover MP39Holder[String] end
    out.push(name, MP39P.in_holder[MP39Holder[String] val](h, MP39K[String]))
    out.push(name, MP39P.in_holder[MP39Holder[String] ref](MP39Holder[String],
      MP39K[String]))
    out.push(name, MP39P.in_holder[MP39Holder[String] val](h, "string"))
    out.push(name, MP39P.specialized[U8](MP39S[U8]))
    out.push(name, MP39P.specialized[U16](MP39S[U16]))
    out.push(name, MP39P.specialized[U8]("string"))
    // The field of a val takes only an MP39K[String val].
    let b: MP39Holder[String box] val = recover MP39Holder[String box] end
    out.push(name, b.field(k))
    out.push(name, MP39Holder[String box].field(k))

class val MP40C
  new val create() => None

primitive MP40Run
  """
  A tuple in a boxed tuple is stored in place if its type is known there, and as
  an object if it isn't. A pattern has to match and capture both forms.
  """
  fun apply(out: _SyncOut) =>
    let name = "match-nested-tuple-in-boxed-tuple"
    let c = MP40C
    let matching = [as Any val:
      (((U8(1), c), U64(2)), U8(3))
      (_any((_any((U8(1), c)), U64(2))), U8(3))
      (_any(((U8(1), c), U64(2))), U8(3))
      ((_any((U8(1), c)), U64(2)), U8(3))
      (((_any(U8(1)), _any(c)), _any(U64(2))), _any(U8(3)))
    ]

    for x in matching.values() do
      out.push(name, _pattern(x, c) + ", " + _union(x, c))
    end

    let other = [as Any val:
      (((U8(9), c), U64(2)), U8(3))
      ((_any((U16(1), c)), U64(2)), U8(3))
      (((U8(1), c, c), U64(2)), U8(3))
      ((_any((U8(1), c, c)), U64(2)), U8(3))
      ((U8(1), U64(2)), U8(3))
      ((_any(U8(1)), U64(2)), U8(3))
      ((c, U64(2)), U8(3))
      (_any(c), U8(3))
      (_any(U64(2)), U8(3))
      (None, U8(3))
    ]

    for x in other.values() do
      out.push(name, _pattern(x, c) + ", " + _union(x, c))
    end

  fun _any(x: Any val): Any val => x

  fun _pattern(x: Any val, c: MP40C): String =>
    match x
    | (((U8(1), let a: MP40C), let b: U64), let d: U8) =>
      if (a is c) and (b == 2) and (d == 3) then "pattern" else "wrong" end
    else
      "no match"
    end

  fun _union(x: Any val, c: MP40C): String =>
    match x
    | let t: ((((((U8, MP40C) | None), U64) | None), U8) | None) =>
      match t
      | (((let n: U8, let a: MP40C), let b: U64), let d: U8) =>
        if (n == 1) and (a is c) and (b == 2) and (d == 3) then
          "union"
        else
          "other values"
        end
      else
        "union without the inner tuples"
      end
    else
      "no match"
    end
