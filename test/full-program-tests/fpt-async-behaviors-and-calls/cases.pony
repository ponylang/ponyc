class AB01Foo
  let n: U64 = 0x4141414141414141
  let s: String ref = String .> append("foo")

class AB01Bar
  let s: String ref = String .> append("bar")
  let n: U64 = 0x4242424242424242

trait tag AB01T1
  be f(a: AB01Foo iso)

trait tag AB01T2
  be f(a: AB01Bar iso)

actor AB01A is (AB01T1 & AB01T2)
  let _out: OutStream
  var _count: U64 = 0
  new create(out: OutStream) => _out = out
  be f(a: (AB01Foo iso | AB01Bar iso)) =>
    match consume a
    | let x: AB01Foo iso => _count = _count + x.s.size().u64()
    | let x: AB01Bar iso => _count = _count + x.s.size().u64()
    end
    if _count == 600 then _out.print("done") end

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB01Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let a = AB01A(sink)
    let t1: AB01T1 = a
    let t2: AB01T2 = a
    var i: U32 = 0
    while i < 100 do
      t1.f(recover AB01Foo end)
      t2.f(recover AB01Bar end)
      i = i + 1
    end
    let exp: String = "done\n"
    a._sync(sink, exp, runner, idx)

class AB02Foo
  let n: U64
  new create(n': U64) => n = n'

trait tag AB02TFun
  fun tag f(a: AB02Foo iso)

trait tag AB02TBe
  be f(a: AB02Foo iso)

actor AB02A is (AB02TFun & AB02TBe)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be f(a: AB02Foo val) => _out.print(a.n.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB02Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let a = AB02A(sink)
    let x: AB02TFun = a
    let y: AB02TBe = a
    x.f(recover AB02Foo(1) end)
    y.f(recover AB02Foo(2) end)
    let exp: String = "1\n2\n"
    a._sync(sink, exp, runner, idx)

interface AB03IFunBox
  fun box apply(s: String)
  fun tag marker_ab03()

actor AB03Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let x: AB03IFunBox = this
    x("hello")

  be apply(s: String) =>
    _runner.done(_idx, s == "hello", "got=" + s)

  fun tag marker_ab03() => None

interface AB04IFunRef
  fun ref apply(s: String)
  fun tag marker_ab04()

actor AB04Main
  let _runner: _Runner
  let _idx: USize

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    let x: AB04IFunRef = this
    x("hello")

  be apply(s: String) =>
    _runner.done(_idx, s == "hello", "got=" + s)

  fun tag marker_ab04() => None

trait tag AB05T
  be f(p: ((None, U8) | (String, U8)))

actor AB05A is AB05T
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx
  be f(p: ((None | String), U8)) =>
    _sink.print("tuple " + p._2.string())
    AB05B(_sink, _exp, _runner, _idx).start()

actor AB05B is AB05T
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  new create(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    _sink = sink
    _exp = exp
    _runner = runner
    _idx = idx
  be start() =>
    let t: AB05T = this
    t.f(("b", 6))
  be f(p: ((None, U8) | (String, U8))) =>
    match p
    | (let s: String, let n: U8) => _sink.print(s + " " + n.string())
    else
      _sink.print("wrong")
    end
    _sink.finish(_exp, _runner, _idx)

class AB05Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let exp: String = "tuple 5\nb 6\n"
    let t: AB05T = AB05A(sink, exp, runner, idx)
    t.f((None, 5))

interface AB06I1[A: Any val]
  fun tag m_ab06(x: A): None
  fun box one_ab06() => None

interface AB06I2
  be m_ab06(x: U8)
  fun box two_ab06() => None

actor AB06Printer
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be m_ab06(x: (U8 | String)) =>
    match x
    | let y: U8 => _out.print("U8 " + y.string())
    | let y: String => _out.print(y)
    end

  fun box one_ab06() => None
  fun box two_ab06() => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB06P[A: Any val]
  fun first(x: (AB06I2 tag & AB06I1[A] tag)) => x.m_ab06(3)
  fun last(x: (AB06I1[A] tag & AB06I2 tag), y: A) => x.m_ab06(y)

class AB06Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let a = AB06Printer(sink)
    AB06P[(U8 | String)].first(a)
    AB06P[(U8 | String)].last(a, "four")
    let exp: String = "U8 3\nfour\n"
    a._sync(sink, exp, runner, idx)

class val AB07Wrap[X: #any*]
  new val create() => None

interface val AB07Named
  fun name_ab07(): String

interface val AB07NamesTakesAny[X: #any*]
  fun k_ab07[T: Any val](t: T): U32
  fun g_ab07(): (AB07Wrap[X] | None)

interface val AB07NamesNeedsName
  fun k_ab07[T: AB07Named](t: T): U32
  fun h_ab07(): U32

class val AB07NamesBoth[X: #any*]
  fun k_ab07[T: Any val](t: T): U32 => 7
  fun g_ab07(): (AB07Wrap[X] | None) => None
  fun h_ab07(): U32 => 8

primitive AB07Names
  fun apply(): U32 =>
    first(None)
    second()

  fun first(x: ((AB07NamesTakesAny[String iso] & AB07NamesNeedsName) | None)) =>
    None

  fun second(): U32 =>
    let i: (AB07NamesTakesAny[String iso^] & AB07NamesNeedsName) =
      AB07NamesBoth[String iso^]
    i.k_ab07[U8](1)

interface val AB07ConstraintsTakesWrap[X: #any*]
  fun k_ab07[T: AB07Wrap[X] val](t: T): U32
  fun g_ab07(): (AB07Wrap[X] | None)

interface val AB07ConstraintsNeedsName
  fun k_ab07[T: AB07Named](t: T): U32
  fun i_ab07(): U32

class val AB07ConstraintsBoth[X: #any*]
  new val create() => None
  fun k_ab07[T: (AB07Wrap[X] val | AB07Named)](t: T): U32 => 8
  fun g_ab07(): (AB07Wrap[X] | None) => None
  fun i_ab07(): U32 => 9

primitive AB07Constraints
  fun apply(): U32 =>
    first(AB07ConstraintsBoth[String iso])
    second()

  fun first(x: AB07ConstraintsBoth[String iso]): U32 => x.i_ab07()

  fun second(): U32 =>
    let i: (AB07ConstraintsTakesWrap[String iso^] & AB07ConstraintsNeedsName) =
      AB07ConstraintsBoth[String iso^]
    i.k_ab07[AB07Wrap[String iso^]](AB07Wrap[String iso^])

class val AB07ReversedWrap[X: #any*]
  new val create() => None

interface val AB07ReversedTakesReversedWrap[X]
  fun k_ab07[T: AB07ReversedWrap[X] val](t: T): U32
  fun g_ab07(): (AB07ReversedWrap[X] | None)

interface val AB07ReversedNeedsName
  fun k_ab07[T: AB07Named](t: T): U32
  fun i_ab07(): U32

class val AB07ReversedBoth[X: #any*]
  new val create() => None
  fun k_ab07[T: (AB07ReversedWrap[X] val | AB07Named)](t: T): U32 => 8
  fun g_ab07(): (AB07ReversedWrap[X] | None) => None
  fun i_ab07(): U32 => 9

primitive AB07Reversed
  fun apply(): U32 =>
    first(AB07ReversedBoth[String iso^])
    second()

  fun first(x: AB07ReversedBoth[String iso^]): U32 => x.i_ab07()

  fun second(): U32 =>
    let i: (AB07ReversedTakesReversedWrap[String iso] & AB07ReversedNeedsName) =
      AB07ReversedBoth[String iso]
    i.k_ab07[AB07ReversedWrap[String iso]](AB07ReversedWrap[String iso])

interface AB07MembersSource[X: #any*]
  fun ref get_ab07(): String iso^
  fun wrap_ab07(): AB07Wrap[X]

class AB07MembersArgument[X: #any*]
  let _x: {(): X} val

  new create(x: {(): X} val) =>
    _x = x

  fun ref get_ab07(): X => _x()
  fun wrap_ab07(): AB07Wrap[X] => AB07Wrap[X]

interface val AB07MembersTakesSource[X: #any*]
  fun k_ab07[T: AB07MembersSource[X] ref](t: T): String
  fun g_ab07(): (AB07Wrap[X] | None)

interface val AB07MembersNeedsName
  fun k_ab07[T: AB07Named](t: T): String
  fun j_ab07(): U32

class val AB07MembersBoth[X: #any*]
  new val create() => None
  fun k_ab07[T: (AB07MembersSource[X] ref | AB07Named)](t: T): String =>
    "MembersBoth"
  fun g_ab07(): (AB07Wrap[X] | None) => None
  fun j_ab07(): U32 => 9

primitive AB07Members
  fun apply(): String =>
    first(AB07MembersBoth[String iso])
    second()

  fun first(x: AB07MembersBoth[String iso]): U32 => x.j_ab07()

  fun second(): String =>
    let i: (AB07MembersTakesSource[String iso^] & AB07MembersNeedsName) =
      AB07MembersBoth[String iso^]
    i.k_ab07[AB07MembersArgument[String iso^]](
      AB07MembersArgument[String iso^]({() => recover String end }))

primitive AB07P1
primitive AB07P2
primitive AB07P3
primitive AB07R1
primitive AB07R2

interface AB07J1
  fun f_ab07(): AB07J1
  fun o_ab07[T: Any val](t: T): U32

interface AB07J2
  fun g_ab07(): AB07J2
  fun o_ab07[T: AB07Named](t: T): U32

interface AB07I1[X, Y]
  fun f_ab07(): AB07I1[Y, X]
  fun o_ab07[T: Any val](t: T): U32

interface AB07I2
  fun g_ab07(): AB07I2
  fun o_ab07[T: AB07Named](t: T): U32

class AB07OnlyI2
  fun g_ab07(): AB07OnlyI2 => AB07OnlyI2
  fun o_ab07[T: AB07Named](t: T): U32 => t.name_ab07().size().u32()

class AB07Q[A, B, C]
  let _n: U32

  new create(n: U32) =>
    _n = n

  fun f_ab07(): AB07Q[B, C, A] => AB07Q[B, C, A](_n + 1)
  fun g_ab07(): AB07Q[B, C, A] => AB07Q[B, C, A](_n + 2)
  fun o_ab07[T: Any val](t: T): U32 => _n

primitive AB07Recursive
  fun apply(): U32 =>
    let only: AB07I2 = AB07OnlyI2
    call[AB07Q[AB07P1, AB07P2, AB07P3]](AB07Q[AB07P1, AB07P2, AB07P3](9))

  fun call[Z: (AB07J1 ref & AB07J2 ref)](z: Z): U32 =>
    let i: (AB07I1[AB07R1, AB07R2] & AB07I2) = z
    i.o_ab07[U8](1)

interface val AB07S1
  fun s_ab07(): AB07S1

interface val AB07S2[X, Y]
  fun s_ab07(): AB07S2[Y, X]

class val AB07Arg[A, B, C]
  new val create() => None
  fun s_ab07(): AB07Arg[B, C, A] => AB07Arg[B, C, A]

interface tag AB07K1
  fun tag f_ab07(): AB07K1
  be o_ab07[T: AB07S2[AB07R1, AB07R2] val](t: T)

interface tag AB07K2
  fun tag g_ab07(): AB07K2
  be o_ab07[T: AB07Named](t: T)

interface tag AB07L1[X, Y]
  fun tag f_ab07(): AB07L1[Y, X]
  be o_ab07[T: AB07S2[AB07R1, AB07R2] val](t: T)

interface tag AB07L2
  fun tag g_ab07(): AB07L2
  be o_ab07[T: AB07Named](t: T)

actor AB07R[A, B, C]
  let _out: (OutStream | None)

  new create(out: (OutStream | None)) =>
    _out = out

  fun tag f_ab07(): AB07R[B, C, A] => AB07R[B, C, A](None)
  fun tag g_ab07(): AB07R[B, C, A] => AB07R[B, C, A](None)

  be o_ab07[T: (AB07S2[AB07R1, AB07R2] val | AB07Named)](t: T) =>
    match _out
    | let out: OutStream => out.print("send recursive: received")
    end

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB07SendRecursive
  fun apply(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    let r = AB07R[AB07P1, AB07P2, AB07P3](sink)
    call[AB07R[AB07P1, AB07P2, AB07P3], AB07Arg[AB07P1, AB07P2, AB07P3]](
      r, AB07Arg[AB07P1, AB07P2, AB07P3])
    r._sync(sink, exp, runner, idx)

  fun call[Z: (AB07K1 tag & AB07K2 tag), T: AB07S1 val](z: Z, t: T) =>
    let i: (AB07L1[AB07R1, AB07R2] & AB07L2) = z
    i.o_ab07[T](t)

class AB07Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print("names: " + AB07Names().string())
    sink.print("constraints: " + AB07Constraints().string())
    sink.print("reversed: " + AB07Reversed().string())
    sink.print("members: " + AB07Members())
    sink.print("recursive: " + AB07Recursive().string())
    let exp: String =
      "names: 7\nconstraints: 8\nreversed: 8\nmembers: MembersBoth\n" +
      "recursive: 9\nsend recursive: received\n"
    AB07SendRecursive(sink, exp, runner, idx)

interface AB08I1
  be m_ab08(x: (U8, U8))
  fun box one_ab08() => None

interface AB08I2[A: Any val]
  be m_ab08(x: (A, U8))
  fun box two_ab08() => None

interface AB08I3
  be m_ab08(x: ((U8, U8) | None))
  fun box three_ab08() => None

actor AB08Printer
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be m_ab08(x: (((U8 | String), U8) | None)) =>
    match x
    | (let y: U8, let z: U8) => _out.print("U8 " + y.string())
    | (let y: String, let z: U8) => _out.print(y)
    | None => _out.print("none")
    end
  fun box one_ab08() => None
  fun box two_ab08() => None
  fun box three_ab08() => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB08P[A: Any val]
  fun f(x: (AB08I1 tag & AB08I2[A] tag & AB08I3 tag)) =>
    x.m_ab08(None)
    x.m_ab08((3, 4))

class AB08Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let p = AB08Printer(sink)
    AB08P[(U8 | String)].f(p)
    let exp: String = "none\nU8 3\n"
    p._sync(sink, exp, runner, idx)

class val AB09Wrap[X: #any*]
  new val create() => None

interface val AB09Named
  fun name_ab09(): String

interface val AB09HasName
  fun k_ab09[T: AB09Named](t: T): String
  fun g_ab09(): U32

interface val AB09HasNameAndWrap[X: #any*]
  fun k_ab09[T: AB09Named](t: T): String
  fun h_ab09(): (AB09Wrap[X] | None)

interface val AB09TakesAny[X: #any*]
  fun k_ab09[T: Any val](t: T): String
  fun i_ab09(): (AB09Wrap[X] | None)

type AB09NeedsName[X: #any*] is (AB09HasName & AB09HasNameAndWrap[X])

class val AB09Receiver[X: #any*]
  new val create() => None
  fun k_ab09[T: Any val](t: T): String => "ran"
  fun g_ab09(): U32 => 1
  fun h_ab09(): (AB09Wrap[X] | None) => None
  fun i_ab09(): (AB09Wrap[X] | None) => None

primitive AB09Names
  fun apply(): String =>
    first(AB09Receiver[String iso])
    second()

  fun first(x: AB09Receiver[String iso]): U32 => x.g_ab09()

  fun second(): String =>
    let i: (AB09TakesAny[String iso^] & AB09NeedsName[String iso^]) =
      AB09Receiver[String iso^]
    i.k_ab09[U8](1)

interface tag AB09SendHasName
  be k_ab09[T: AB09Named](t: T)
  fun tag g_ab09(): U32

interface tag AB09SendHasNameAndWrap[X: #any*]
  be k_ab09[T: AB09Named](t: T)
  fun tag h_ab09(): (AB09Wrap[X] | None)

interface tag AB09SendTakesAny[X: #any*]
  be k_ab09[T: Any val](t: T)
  fun tag i_ab09(): (AB09Wrap[X] | None)

type AB09SendNeedsName[
  X: #any*] is (AB09SendHasName & AB09SendHasNameAndWrap[X])

actor AB09SendReceiver[X: #any*]
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be k_ab09[T: Any val](t: T) => _out.print("send: ran")
  fun tag g_ab09(): U32 => 1
  fun tag h_ab09(): (AB09Wrap[X] | None) => None
  fun tag i_ab09(): (AB09Wrap[X] | None) => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB09Send
  // Reach [String iso] before [String iso^].
  fun apply(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    first(AB09SendReceiver[String iso](sink))
    second(sink, exp, runner, idx)

  fun first(x: AB09SendReceiver[String iso]): U32 => x.g_ab09()

  fun second(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    let r = AB09SendReceiver[String iso^](sink)
    let i: (AB09SendTakesAny[String iso^] & AB09SendNeedsName[String iso^]) =
      r
    i.k_ab09[U8](1)
    r._sync(sink, exp, runner, idx)

primitive AB09P1
primitive AB09P2
primitive AB09P3
primitive AB09R1
primitive AB09R2

interface AB09RecursiveHasName
  fun g_ab09(): U32
  fun k_ab09[T: AB09Named](t: T): String

interface AB09J1
  fun h_ab09(): AB09J1
  fun k_ab09[T: AB09Named](t: T): String

interface AB09J2
  fun i_ab09(): AB09J2
  fun k_ab09[T: Any val](t: T): String

interface AB09I1[X, Y]
  fun h_ab09(): AB09I1[Y, X]
  fun k_ab09[T: AB09Named](t: T): String

interface AB09I2[X, Y]
  fun i_ab09(): AB09I2[Y, X]
  fun k_ab09[T: Any val](t: T): String

type AB09RecursiveNeedsName is (AB09RecursiveHasName & AB09I1[AB09R1, AB09R2])

class AB09Q[A, B, C]
  new create() => None
  fun g_ab09(): U32 => 1
  fun h_ab09(): AB09Q[B, C, A] => AB09Q[B, C, A]
  fun i_ab09(): AB09Q[B, C, A] => AB09Q[B, C, A]
  fun k_ab09[T: Any val](t: T): String => "ran"

primitive AB09Recursive
  fun apply(): String =>
    call[AB09Q[AB09P1, AB09P2, AB09P3]](AB09Q[AB09P1, AB09P2, AB09P3])

  fun call[Z: (AB09RecursiveHasName ref & AB09J1 ref & AB09J2 ref)](z: Z)
    : String =>
    let i: (AB09I2[AB09R1, AB09R2] & AB09RecursiveNeedsName) = z
    i.k_ab09[U8](1)

class AB09Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print("names: " + AB09Names())
    sink.print("recursive: " + AB09Recursive())
    let exp: String = "names: ran\nrecursive: ran\nsend: ran\n"
    AB09Send(sink, exp, runner, idx)

class val AB10Holder[A]
  new val create() => None

primitive AB10Show
  fun apply(x: Any val): String =>
    match x
    | let _: AB10Holder[String ref] => "ref"
    | let _: AB10Holder[String val] => "val"
    | let _: AB10Holder[String box] => "box"
    else
      "other"
    end

class AB10C
  new create() => None
  fun box st(): AB10Holder[this->String ref] => AB10Holder[this->String ref]
  fun box eq(that: AB10Holder[this->String ref]): Bool =>
    AB10Show(AB10Holder[this->String ref]) == AB10Show(that)

class AB10D
  new create() => None
  fun box st(): AB10Holder[this->String ref] => AB10Holder[this->String ref]

primitive AB10Pairs
  fun iso_iso(x: (AB10C iso | AB10D iso)): AB10Holder[String ref] => x.st()
  fun iso_trn(x: (AB10C iso | AB10D trn)): AB10Holder[String box] => x.st()
  fun iso_trn_eph(x: (AB10C iso | AB10D trn)): AB10Holder[String ref] =>
    (consume x).st()
  fun iso_ref(x: (AB10C iso | AB10D ref)): AB10Holder[String ref] => x.st()
  fun iso_val(x: (AB10C iso | AB10D val)): AB10Holder[String box] => x.st()
  fun iso_box(x: (AB10C iso | AB10D box)): AB10Holder[String box] =>
    (consume x).st()
  fun trn_trn(x: (AB10C trn | AB10D trn)): AB10Holder[String box] => x.st()
  fun trn_trn_eph(x: (AB10C trn | AB10D trn)): AB10Holder[String ref] =>
    (consume x).st()
  fun trn_ref(x: (AB10C trn | AB10D ref)): AB10Holder[String box] => x.st()
  fun trn_ref_eph(x: (AB10C trn | AB10D ref)): AB10Holder[String ref] =>
    (consume x).st()
  fun trn_val(x: (AB10C trn | AB10D val)): AB10Holder[String box] => x.st()
  fun trn_box(x: (AB10C trn | AB10D box)): AB10Holder[String box] => x.st()
  fun ref_ref(x: (AB10C ref | AB10D ref)): AB10Holder[String ref] => x.st()
  fun ref_val(x: (AB10C ref | AB10D val)): AB10Holder[String box] => x.st()
  fun ref_box(x: (AB10C ref | AB10D box)): AB10Holder[String box] => x.st()
  fun val_val(x: (AB10C val | AB10D val)): AB10Holder[String val] => x.st()
  fun val_box(x: (AB10C val | AB10D box)): AB10Holder[String box] => x.st()
  fun box_box(x: (AB10C box | AB10D box)): AB10Holder[String box] => x.st()
  fun trn_direct(x: AB10C trn): AB10Holder[String box] => x.st()
  fun trn_direct_eph(x: AB10C trn): AB10Holder[String ref] => (consume x).st()

class AB10C1
  new create() => None
  fun box m_ab10(): Any val => AB10Holder[this->String ref]

class AB10C2Ref
  new create() => None
  fun ref m_ab10(): Any val => "C2"

class AB10C2Val
  new create() => None
  fun val m_ab10(): Any val => "C2"

class AB10C2Tag
  new create() => None
  fun tag m_ab10(): Any val => "C2"

actor AB10A2
  be m_ab10() => None

primitive AB10C2Primitive
  fun box m_ab10(): Any val => AB10Holder[this->String ref]

primitive AB10Kinds
  fun ref_ref(x: (AB10C1 ref | AB10C2Ref ref)): Any val => x.m_ab10()
  fun trn_ref(x: (AB10C1 trn | AB10C2Ref ref)): Any val => x.m_ab10()
  fun trn_ref_eph(x: (AB10C1 trn | AB10C2Ref ref)): Any val =>
    (consume x).m_ab10()
  fun iso_val(x: (AB10C1 iso | AB10C2Val iso)): Any val => (consume x).m_ab10()
  fun val_val(x: (AB10C2Val val | AB10C1 val)): Any val => x.m_ab10()
  fun ref_tag(x: (AB10C1 ref | AB10C2Tag ref)): Any val => x.m_ab10()
  fun mixed_tag(x: (AB10C2Tag ref | AB10C1 val)): Any val => x.m_ab10()
  fun val_tag(x: (AB10C1 val | AB10C2Tag val)): Any val => x.m_ab10()
  fun val_primitive(x: (AB10C1 val | AB10C2Primitive)): Any val => x.m_ab10()
  fun ref_primitive(x: (AB10C1 ref | AB10C2Primitive)): Any val => x.m_ab10()
  fun ref_actor(x: (AB10C1 ref | AB10A2 ref)): (Any val | None) => x.m_ab10()

primitive AB10Branch
  fun fetch(x: (AB10C ref | AB10D trn)): (AB10Holder[String box] | None) =>
    x.st()

  fun apply(x: (AB10C ref | AB10D trn)): String =>
    match \exhaustive\ fetch(consume x)
    | let _: AB10Holder[String box] => "holder"
    | None => "none"
    end

interface AB10ValM
  fun val m_ab10(): Any val

interface AB10HasSt
  fun box st(): Any val

interface AB10HasTrnSt
  fun trn st(): Any val

class AB10Outer
  let _c: AB10C trn = recover trn AB10C end
  let _d: AB10D trn = recover trn AB10D end
  new create() => None
  fun box open_union(d: (AB10D ref | None)): String =>
    let h: AB10Holder[String box] =
      (match d
      | let dr: AB10D ref => dr
      | None => _c
      end).st()
    AB10Show(h)
  fun box open_both(c: (this->AB10C ref | None)): String =>
    let h: Any val =
      (match c
      | let cr: this->AB10C ref => cr
      | None => _d
      end).st()
    AB10Show(h)
  fun box open_same_trn(use_c: Bool): String =>
    let h: AB10Holder[this->String box] =
      (if use_c then _c else _d end).st()
    AB10Show(h)

interface AB10SpecGet[A: Any #any]
  fun box get(): (U8 | String)
  fun box get(): U8 iftype A <: AB10Holder[this->String ref] ref
  fun box record(out: Array[String] ref)
  fun box record(out: Array[String] ref)
    iftype A <: AB10Holder[this->String ref] ref

interface AB10Marker
  fun box mark(): None

class AB10SpecImpl[A: Any #any] is (AB10SpecGet[A] & AB10Marker)
  new trn create() => None
  fun box get(): (U8 | String) => "default"
  fun box get(): U8 iftype A <: AB10Holder[this->String ref] ref => 1
  fun box record(out: Array[String] ref) => out.push("default")
  fun box record(out: Array[String] ref)
    iftype A <: AB10Holder[this->String ref] ref
  =>
    out.push("spec")
  fun box mark(): None => None

class AB10IsoWrap
  new iso create() => None

class AB10TrnWrap
  new trn create() => None

class AB10Origin
  new create() => None

primitive AB10TypeArgument
  fun st[A: (AB10C ref | AB10D trn)](x: A): Any val => (consume x).st()
  fun val_m[A: AB10ValM iso](x: A): Any val => (consume x).m_ab10()
  fun trn_iface(x: AB10HasTrnSt trn): Any val => (consume x).st()
  fun open_trn_union[A: (AB10HasSt trn | AB10HasSt ref)](
    x: (A | AB10D ref))
    : String
  =>
    let h: Any val = x.st()
    AB10Show(h)
  fun open_diff_origin[T: AB10Origin #read, U: AB10Origin #read](
    x: (T->AB10C trn | U->AB10D trn))
    : String
  =>
    let h: Any val = x.st()
    AB10Show(h)
  fun partial_trn(x: AB10C trn): String =>
    let g: {ref(): AB10Holder[String box]} = (consume x)~st()
    AB10Show(g())
  fun partial_union(x: (AB10C trn | AB10D ref)): String =>
    let g: {ref(): AB10Holder[String box]} = (consume x)~st()
    AB10Show(g())
  fun match_eq_trn(x: AB10C trn): String =>
    let hb: AB10Holder[String box] = AB10Holder[String box]
    let m1: String = match hb | x => "box" else "no" end
    let hr: AB10Holder[String ref] = AB10Holder[String ref]
    let m2: String = match hr | (consume x) => "ref" else "no" end
    m1 + " " + m2
  fun iso_trn_spec[
    W: AB10IsoWrap iso,
    T: AB10TrnWrap trn,
    I: (AB10SpecGet[AB10Holder[String ref] ref] trn & AB10Marker trn)](
    x: W->T->I)
    : U8
  =>
    x.get()
  fun trn_iso_spec[
    T: AB10TrnWrap trn,
    I: (AB10SpecGet[AB10Holder[String ref] ref] iso & AB10Marker iso)](
    x: T->I)
    : U8
  =>
    x.get()
  fun trn_noneph_and_eph_spec[
    I: (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
    x: I)
    : String
  =>
    let a: U8 = x.get()
    let b: String =
      match (consume x).get()
      | let s: String => s
      | let n: U8 => n.string()
      end
    a.string() + " " + b
  fun trn_partial_spec[
    I: (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
    x: I)
    : U8
  =>
    let g = (consume x)~get()
    g()
  fun trn_chain_spec[
    I: (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
    x: I,
    out: Array[String] ref)
  =>
    (consume x).>record(out)

class AB10Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print("iso iso " + AB10Show(AB10Pairs.iso_iso(recover iso AB10C end)) +
      " " +
      AB10Show(AB10Pairs.iso_iso(recover iso AB10D end)))
    sink.print("iso trn " + AB10Show(AB10Pairs.iso_trn(recover iso AB10C end)) +
      " " +
      AB10Show(AB10Pairs.iso_trn(recover trn AB10D end)))
    sink.print("iso trn eph " +
      AB10Show(AB10Pairs.iso_trn_eph(recover iso AB10C end)) + " " +
      AB10Show(AB10Pairs.iso_trn_eph(recover trn AB10D end)))
    sink.print("iso ref " + AB10Show(AB10Pairs.iso_ref(recover iso AB10C end)) +
      " " +
      AB10Show(AB10Pairs.iso_ref(AB10D)))
    sink.print("iso val " + AB10Show(AB10Pairs.iso_val(recover iso AB10C end)) +
      " " +
      AB10Show(AB10Pairs.iso_val(recover val AB10D end)))
    sink.print("iso box " + AB10Show(AB10Pairs.iso_box(recover iso AB10C end)) +
      " " +
      AB10Show(AB10Pairs.iso_box(recover box AB10D end)))
    sink.print("trn trn " + AB10Show(AB10Pairs.trn_trn(recover trn AB10C end)) +
      " " +
      AB10Show(AB10Pairs.trn_trn(recover trn AB10D end)))
    sink.print("trn trn eph " +
      AB10Show(AB10Pairs.trn_trn_eph(recover trn AB10C end)) + " " +
      AB10Show(AB10Pairs.trn_trn_eph(recover trn AB10D end)))
    sink.print("trn ref " + AB10Show(AB10Pairs.trn_ref(recover trn AB10C end)) +
      " " +
      AB10Show(AB10Pairs.trn_ref(AB10D)))
    sink.print("trn ref eph " +
      AB10Show(AB10Pairs.trn_ref_eph(recover trn AB10C end)) + " " +
      AB10Show(AB10Pairs.trn_ref_eph(AB10D)))
    sink.print("trn val " + AB10Show(AB10Pairs.trn_val(recover trn AB10C end)) +
      " " +
      AB10Show(AB10Pairs.trn_val(recover val AB10D end)))
    sink.print("trn box " + AB10Show(AB10Pairs.trn_box(recover trn AB10C end)) +
      " " +
      AB10Show(AB10Pairs.trn_box(recover box AB10D end)))
    sink.print("ref ref " + AB10Show(AB10Pairs.ref_ref(AB10C)) + " " +
      AB10Show(AB10Pairs.ref_ref(AB10D)))
    sink.print("ref val " + AB10Show(AB10Pairs.ref_val(AB10C)) + " " +
      AB10Show(AB10Pairs.ref_val(recover val AB10D end)))
    sink.print("ref box " + AB10Show(AB10Pairs.ref_box(AB10C)) + " " +
      AB10Show(AB10Pairs.ref_box(recover box AB10D end)))
    sink.print("val val " + AB10Show(AB10Pairs.val_val(recover val AB10C end)) +
      " " +
      AB10Show(AB10Pairs.val_val(recover val AB10D end)))
    sink.print("val box " + AB10Show(AB10Pairs.val_box(recover val AB10C end)) +
      " " +
      AB10Show(AB10Pairs.val_box(recover box AB10D end)))
    sink.print("box box " + AB10Show(AB10Pairs.box_box(recover box AB10C end)) +
      " " +
      AB10Show(AB10Pairs.box_box(recover box AB10D end)))
    sink.print("trn direct " +
      AB10Show(AB10Pairs.trn_direct(recover trn AB10C end)) + " " +
      AB10Show(AB10Pairs.trn_direct_eph(recover trn AB10C end)))
    sink.print("ref_ref " + AB10Show(AB10Kinds.ref_ref(AB10C1)))
    sink.print("trn_ref " + AB10Show(AB10Kinds.trn_ref(recover trn AB10C1 end)))
    sink.print("trn_ref_eph " +
      AB10Show(AB10Kinds.trn_ref_eph(recover trn AB10C1 end)))
    sink.print("iso_val " + AB10Show(AB10Kinds.iso_val(recover iso AB10C1 end)))
    sink.print("val_val " + AB10Show(AB10Kinds.val_val(recover val AB10C1 end)))
    sink.print("ref_tag " + AB10Show(AB10Kinds.ref_tag(AB10C1)))
    sink.print("mixed_tag " +
      AB10Show(AB10Kinds.mixed_tag(recover val AB10C1 end)))
    sink.print("val_tag " + AB10Show(AB10Kinds.val_tag(recover val AB10C1 end)))
    sink.print("val_primitive " +
      AB10Show(AB10Kinds.val_primitive(recover val AB10C1 end)) + " " +
      AB10Show(AB10Kinds.val_primitive(AB10C2Primitive)))
    sink.print("ref_primitive " + AB10Show(AB10Kinds.ref_primitive(AB10C1)) +
      " " +
      AB10Show(AB10Kinds.ref_primitive(AB10C2Primitive)))
    sink.print("ref_actor " +
      match AB10Kinds.ref_actor(AB10C1)
      | let x: Any val => AB10Show(x)
      end)
    sink.print("others " +
      match AB10Kinds.iso_val(recover iso AB10C2Val end)
      | let s: String => s
      else
        "other"
      end)
    sink.print("branch " + AB10Branch(AB10C) + " " +
      AB10Branch(recover trn AB10D end))
    sink.print("type argument " +
      AB10Show(AB10TypeArgument.st[(AB10C ref | AB10D trn)](AB10C)) + " " +
      AB10Show(AB10TypeArgument.st[(AB10C ref |
        AB10D trn)](recover trn AB10D end)))
    sink.print("type argument val " +
      AB10Show(AB10TypeArgument.val_m[(AB10C1 iso |
        AB10C2Val iso)](recover iso AB10C1 end)) + " " +
      AB10Show(AB10TypeArgument.val_m[(AB10C2Val iso |
        AB10C1 iso)](recover iso AB10C1 end)) + " " +
      AB10Show(AB10TypeArgument.val_m[AB10C1 iso](recover iso AB10C1 end)))
    sink.print("trn iface " +
      AB10Show(AB10TypeArgument.trn_iface(recover trn AB10C end)))
    let o_ref: AB10Outer ref = AB10Outer
    let o_val: AB10Outer val = recover val AB10Outer end
    sink.print("open trn union " +
      o_ref.open_union(AB10D) + " " +
      o_ref.open_union(None) + " " +
      o_val.open_union(AB10D) + " " +
      o_val.open_union(None) + " " +
      o_ref.open_both(AB10C) + " " +
      o_ref.open_both(None) + " " +
      o_val.open_both(recover val AB10C end) + " " +
      o_val.open_both(None) + " " +
      o_ref.open_same_trn(true) + " " +
      o_ref.open_same_trn(false) + " " +
      o_val.open_same_trn(true) + " " +
      o_val.open_same_trn(false) + " " +
      AB10TypeArgument.open_trn_union[AB10C trn](AB10D) + " " +
      AB10TypeArgument.open_trn_union[AB10C trn](recover trn AB10C end) + " " +
      AB10TypeArgument.open_trn_union[AB10C ref](AB10D) + " " +
      AB10TypeArgument.open_trn_union[AB10C ref](AB10C))
    sink.print("diff origin " +
      AB10TypeArgument.open_diff_origin[AB10Origin val, AB10Origin ref](
        recover val AB10C end) + " " +
      AB10TypeArgument.open_diff_origin[AB10Origin val, AB10Origin ref](
        recover trn AB10D end))
    sink.print("partial " +
      AB10TypeArgument.partial_trn(recover trn AB10C end) + " " +
      AB10TypeArgument.partial_union(recover trn AB10C end) + " " +
      AB10TypeArgument.partial_union(AB10D))
    sink.print("match eq " +
      AB10TypeArgument.match_eq_trn(recover trn AB10C end))
    let spec_x: AB10SpecImpl[AB10Holder[String ref] ref] iso =
      recover iso AB10SpecImpl[AB10Holder[String ref] ref] end
    let spec_y: AB10SpecImpl[AB10Holder[String ref] ref] iso =
      recover iso AB10SpecImpl[AB10Holder[String ref] ref] end
    sink.print("iso trn spec " +
      AB10TypeArgument.iso_trn_spec[
        AB10IsoWrap iso,
        AB10TrnWrap trn,
        (AB10SpecGet[AB10Holder[String ref] ref] trn & AB10Marker trn)](
        consume spec_x).string() + " " +
      AB10TypeArgument.trn_iso_spec[
        AB10TrnWrap trn,
        (AB10SpecGet[AB10Holder[String ref] ref] iso & AB10Marker iso)](
        consume spec_y).string())
    let spec_b1: AB10SpecImpl[AB10Holder[String box] ref] trn =
      AB10SpecImpl[AB10Holder[String box] ref]
    let spec_b2: AB10SpecImpl[AB10Holder[String box] ref] trn =
      AB10SpecImpl[AB10Holder[String box] ref]
    let spec_b3: AB10SpecImpl[AB10Holder[String box] ref] trn =
      AB10SpecImpl[AB10Holder[String box] ref]
    let chain_out: Array[String] ref = Array[String]
    AB10TypeArgument.trn_chain_spec[
      (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
      consume spec_b3, chain_out)
    let chain_res = try chain_out(0)? else "missing" end
    sink.print("trn spec " +
      AB10TypeArgument.trn_noneph_and_eph_spec[
        (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
        consume spec_b1) + " " +
      AB10TypeArgument.trn_partial_spec[
        (AB10SpecGet[AB10Holder[String box] ref] trn & AB10Marker trn)](
        consume spec_b2).string() + " " +
      chain_res)
    let exp: String =
      "iso iso ref ref\niso trn box box\niso trn eph ref ref\n" +
      "iso ref ref ref\niso val box box\niso box box box\n" +
      "trn trn box box\ntrn trn eph ref ref\ntrn ref box box\n" +
      "trn ref eph ref ref\ntrn val box box\ntrn box box box\n" +
      "ref ref ref ref\nref val box box\nref box box box\n" +
      "val val val val\nval box box box\nbox box box box\n" +
      "trn direct box ref\nref_ref ref\ntrn_ref box\ntrn_ref_eph ref\n" +
      "iso_val ref\nval_val val\nref_tag ref\nmixed_tag box\n" +
      "val_tag val\nval_primitive val val\nref_primitive box box\n" +
      "ref_actor ref\nothers C2\nbranch holder holder\n" +
      "type argument ref ref\ntype argument val ref ref ref\n" +
      "trn iface box\n" +
      "open trn union box box box box box box val val " +
      "box box val val box box ref ref\n" +
      "diff origin box box\n" +
      "partial box box box\n" +
      "match eq box ref\n" +
      "iso trn spec 1 1\n" +
      "trn spec 1 default 1 spec\n"
    sink.finish(exp, runner, idx)

interface tag AB11Runs
  be run_ab11(out: OutStream, x: String)

interface tag AB11Gives
  be give_ab11[A: Stringable val](out: OutStream, x: A)

trait tag AB11Goes
  be go(out: OutStream, x: (U64, U8), y: U8 = 7)

  fun tag go_from_default(out: OutStream) =>
    go(out, (1, 2))
    this .> go(out, (3, 4)) .> go(out where y = 9, x = (5, 6))

actor AB11Function is AB11Goes
  fun tag run_ab11(out: OutStream, x: (String | None)) =>
    out.print("function run " + x.string())

  fun tag give_ab11[A: Stringable val](out: OutStream, x: A) =>
    out.print("function give " + x.string())

  fun tag go(out: OutStream, x: (Any val | None), y: U8 = 7) =>
    match x
    | (let a: U64, let b: U8) =>
      out.print(
        "function go " + a.string() + " " + b.string() + " " + y.string())
    else
      out.print("wrong argument")
    end

actor AB11Equivalent[A]
  fun tag run_ab11(out: OutStream, x: String) =>
    out.print("equivalent run " + x)

class val AB11Class
  new val create() => None

  fun tag run_ab11(out: OutStream, x: String) =>
    out.print("class run " + x)

actor AB11Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let out: OutStream = sink
    let function = AB11Function

    call[AB11Function](function, out)
    out.print((chain[AB11Function](function, out) is function).string())
    partially[AB11Function](function, out)
    give_ab11[AB11Function](function, out)
    function.go_from_default(out)

    let equivalent: AB11Equivalent[(U8 | None)] = AB11Equivalent[(None | U8)]
    call[AB11Equivalent[(U8 | None)]](equivalent, out)

    call[AB11Class](AB11Class, out)
    let c = AB11Class
    out.print((chain[AB11Class](c, out) is c).string())

    call[AB11Main](this, out)
    out.print("end of create")
    let exp: String =
      "function run call\nfunction run one\nfunction run two\ntrue\n" +
      "function run partially\nfunction give 3\nfunction go 1 2 7\n" +
      "function go 3 4 7\nfunction go 5 6 9\nequivalent run call\n" +
      "class run call\nclass run one\nclass run two\ntrue\nend of create\n" +
      "behavior run call\n"
    _sync(sink, exp, runner, idx)

  be run_ab11(out: OutStream, x: String) =>
    out.print("behavior run " + x)

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

  fun call[A: AB11Runs #any](a: A, out: OutStream) =>
    a.run_ab11(out, "call")

  fun chain[A: AB11Runs #any](a: A, out: OutStream): A =>
    a .> run_ab11(out, "one") .> run_ab11(out, "two")

  fun partially[A: AB11Runs tag](a: A, out: OutStream) =>
    let f = a~run_ab11(out, "partially")
    f()

  fun give_ab11[A: AB11Gives #any](a: A, out: OutStream) =>
    a.give_ab11[U8](out, 3)

class val AB12Wrap[X: #any*]
  new val create() => None

interface AB12Source
  fun ref get_ab12(): String iso^

class AB12Maker[X: #any*]
  let _make: {(): X} val

  new create(make: {(): X} val) =>
    _make = make

  fun ref get_ab12(): X => _make()

interface val AB12TakesSource
  fun f_ab12[A: AB12Source ref](a: A): String

class val AB12SourceReceiver
  new val create() => None
  fun f_ab12[A: AB12Source ref](a: A): String => a.get_ab12()

primitive AB12EphemeralInMember
  fun apply(): String =>
    let t: AB12TakesSource = AB12SourceReceiver
    t.f_ab12[AB12Maker[String iso^]](
      AB12Maker[String iso^]({() => recover String .> append("ran") end }))

type AB12WrapAlias is AB12Wrap[String iso^] val

interface val AB12TakesAlias
  fun f_ab12[A: AB12WrapAlias](a: A): String

class val AB12AliasReceiver
  new val create() => None
  fun f_ab12[A: AB12WrapAlias](a: A): String => "ran"

primitive AB12EphemeralInAlias
  fun apply(): String =>
    let t: AB12TakesAlias = AB12AliasReceiver
    t.f_ab12[AB12Wrap[String iso^]](AB12Wrap[String iso^])

interface val AB12TakesTag
  fun f_ab12[A: Any tag](): String

class val AB12TagReceiver
  new val create() => None
  fun f_ab12[A: Any tag](): String => "ran"

primitive AB12AliasedIso
  fun apply(): String => call[String iso](AB12TagReceiver)
  fun call[A: Any iso](t: AB12TakesTag): String => t.f_ab12[A!]()

class AB12Holder[A]
  new create() => None

trait AB12TakesHolder
  new create()
  fun f_ab12[B: AB12Holder[this->String ref] ref](b: B): String

trait AB12TakesAnyRef
  fun f_ab12[B: Any ref](b: B): String

class AB12HolderReceiver is AB12TakesHolder
  new create() => None
  fun f_ab12[B: AB12Holder[this->String ref] ref](b: B): String =>
    "HolderReceiver"

class AB12AnyRefReceiver is AB12TakesAnyRef
  fun f_ab12[B: Any ref](b: B): String => "AnyRefReceiver"

primitive AB12UnionReceiver
  fun apply(): String =>
    call(AB12HolderReceiver) + " " + call(recover val AB12AnyRefReceiver end)

  fun call(t: (AB12TakesHolder ref | AB12TakesAnyRef val)): String =>
    t.f_ab12[AB12Holder[String box] ref](AB12Holder[String box])

  fun generic(): String =>
    call_generic[AB12HolderReceiver ref](AB12HolderReceiver)

  fun call_generic[Z: AB12TakesHolder #read](z: Z): String =>
    z.f_ab12[AB12Holder[Z->String ref] ref](AB12Holder[Z->String ref])

interface val AB12HasWrap
  fun wrap_ab12(): AB12Wrap[String iso^]

class val AB12Wrapped[X: #any*]
  new val create() => None
  fun wrap_ab12(): AB12Wrap[X] => AB12Wrap[X]

interface tag AB12SendTakesWrap
  be f_ab12[A: AB12HasWrap](a: A)

actor AB12SendReceiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out
    _out.print("behavior: created")

  be f_ab12[A: AB12HasWrap](a: A) =>
    _out.print("behavior: ran")

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB12Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print("ephemeral in member: " + AB12EphemeralInMember())
    sink.print("ephemeral in alias: " + AB12EphemeralInAlias())
    sink.print("aliased iso: " + AB12AliasedIso())
    sink.print("union: " + AB12UnionReceiver())
    sink.print("generic: " + AB12UnionReceiver.generic())

    let r = AB12SendReceiver(sink)
    let t: AB12SendTakesWrap = r
    t.f_ab12[AB12Wrapped[String iso^]](AB12Wrapped[String iso^])
    let exp: String =
      "ephemeral in member: ran\nephemeral in alias: ran\n" +
      "aliased iso: ran\nunion: HolderReceiver AnyRefReceiver\n" +
      "generic: HolderReceiver\nbehavior: created\nbehavior: ran\n"
    r._sync(sink, exp, runner, idx)

trait tag AB13A
  be f(x: U8)

trait tag AB13B
  be f(x: (U8 | None))

actor AB13Both is (AB13A & AB13B)
  let _main: AB13Main
  new create(main: AB13Main) => _main = main
  be f(x: (U8 | None)) =>
    _main.done(if x is None then 1 else 0 end)

actor AB13OnlyA is AB13A
  let _main: AB13Main
  new create(main: AB13Main) => _main = main
  be f(x: U8) => _main.done(x)

// Do not reorder: call go before later so ponyc reaches (AB13B & AB13A).f
// before AB13OnlyA.
actor AB13Main
  let _runner: _Runner
  let _idx: USize
  var _sum: U8 = 0
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    go(AB13Both(this))
    later()

  fun go(x: (AB13B & AB13A)) =>
    x.f(None)

  fun later() =>
    let a: AB13A = AB13OnlyA(this)
    a.f(2)

  be done(n: U8) =>
    if _pending == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _sum = _sum + n
    _pending = _pending - 1
    if _pending == 0 then
      _runner.done(_idx, _sum == 3, "sum=" + _sum.string() + " expected=3")
    end

// Do not change parameter types or order on AB14T1.f / AB14T2.f: both
// signatures mangle to the same name if val trace kind is 'i'.
trait tag AB14T1
  be f(a: (None | String | Array[U8] val), b: I32, c: String)

trait tag AB14T2
  be f(a: I32, b: String, c: (None | String | Array[U8] val))

actor AB14A is (AB14T1 & AB14T2)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be f(a: Any val, b: Any val, c: Any val) =>
    _out.print(AB14Show(a) + " " + AB14Show(b) + " " + AB14Show(c))

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB14Show
  fun apply(x: Any val): String =>
    match x
    | let s: Stringable val => s.string()
    else "?" end

class AB14Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let a = AB14A(sink)
    let t1: AB14T1 = a
    t1.f("a", 1, "c")
    let t2: AB14T2 = a
    t2.f(2, "b", "c")
    let exp: String = "a 1 c\n2 b c\n"
    a._sync(sink, exp, runner, idx)

struct AB15S
  var a: U64 = 1

interface tag AB15TakesIso
  be send_struct_ab15(x: AB15S iso)
  be send_pointer_ab15(x: Pointer[U8] iso)
  be send_nullable_ab15(x: NullablePointer[AB15S] iso)
  be one_ab15()

interface tag AB15TakesVal
  be send_struct_ab15(x: AB15S val)
  be send_pointer_ab15(x: Pointer[U8] val)
  be send_nullable_ab15(x: NullablePointer[AB15S] val)
  be two_ab15()

actor AB15Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be send_struct_ab15(x: AB15S tag) =>
    _out.print("struct")

  be send_pointer_ab15(x: Pointer[U8] tag) =>
    _out.print("pointer")

  be send_nullable_ab15(x: NullablePointer[AB15S] tag) =>
    _out.print("nullable pointer")

  be one_ab15() => None
  be two_ab15() => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB15Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let receiver = AB15Receiver(sink)
    iso_first(receiver)
    val_first(receiver)
    let exp: String =
      "struct\npointer\nnullable pointer\nstruct\npointer\n" +
      "nullable pointer\n"
    receiver._sync(sink, exp, runner, idx)

  fun iso_first(x: (AB15TakesIso & AB15TakesVal)) =>
    x.send_struct_ab15(recover iso AB15S end)
    x.send_pointer_ab15(recover iso Pointer[U8] end)
    x.send_nullable_ab15(recover iso NullablePointer[AB15S].none() end)

  fun val_first(x: (AB15TakesVal & AB15TakesIso)) =>
    x.send_struct_ab15(recover val AB15S end)
    x.send_pointer_ab15(recover val Pointer[U8] end)
    x.send_nullable_ab15(recover val NullablePointer[AB15S].none() end)

struct AB16S
  var a: U64 = 1

interface tag AB16TakesIso
  be send_struct_ab16(x: AB16S iso)
  be send_pointer_ab16(x: Pointer[U8] iso)
  be send_nullable_ab16(x: NullablePointer[AB16S] iso)
  be one_ab16()

interface tag AB16TakesVal
  be send_struct_ab16(x: AB16S val)
  be send_pointer_ab16(x: Pointer[U8] val)
  be send_nullable_ab16(x: NullablePointer[AB16S] val)
  be two_ab16()

actor AB16ValReceiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be send_struct_ab16(x: AB16S val) =>
    _out.print("struct " + x.a.string())

  be send_pointer_ab16(x: Pointer[U8] val) =>
    _out.print("pointer " + x.is_null().string())

  be send_nullable_ab16(x: NullablePointer[AB16S] val) =>
    _out.print("nullable pointer " + x.is_none().string())

  be one_ab16() => None
  be two_ab16() => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB16Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let receiver = AB16ValReceiver(sink)
    iso_first(receiver)
    val_first(receiver)
    let exp: String =
      "struct 1\npointer true\nnullable pointer true\nstruct 1\n" +
      "pointer true\nnullable pointer true\n"
    receiver._sync(sink, exp, runner, idx)

  fun iso_first(x: (AB16TakesIso & AB16TakesVal)) =>
    x.send_struct_ab16(recover iso AB16S end)
    x.send_pointer_ab16(recover iso Pointer[U8] end)
    x.send_nullable_ab16(recover iso NullablePointer[AB16S].none() end)

  fun val_first(x: (AB16TakesVal & AB16TakesIso)) =>
    x.send_struct_ab16(recover val AB16S end)
    x.send_pointer_ab16(recover val Pointer[U8] end)
    x.send_nullable_ab16(recover val NullablePointer[AB16S].none() end)

interface AB17I1
  fun tag m_ab17(x: String): None
  fun box one_ab17() => None

interface AB17I2
  be m_ab17(x: (String | None))
  fun box two_ab17() => None

actor AB17R
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be before(x: String) => _out.print("before")
  be m_ab17(x: (String | None)) => _out.print("got")
  be other(x: String) => _out.print("other")

  fun box one_ab17() => None
  fun box two_ab17() => None

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

primitive AB17P
  fun f(x: (AB17I1 tag & AB17I2 tag)) => x.m_ab17("a")

class AB17Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let r = AB17R(sink)
    r.before("x")
    AB17P.f(r)
    r.other("x")
    let exp: String = "before\ngot\nother\n"
    r._sync(sink, exp, runner, idx)

primitive AB18Make
  fun union(): ((U8, String val) | (U8, Array[U8] val)) =>
    (1, "a")

type _AB18Union is ((U8, String val) | (U8, Array[U8] val))
type _AB18Param is (U8, Any val)

primitive AB18MakeAlias
  fun apply(): _AB18Union => (2, "b")

actor AB18Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be take(t: (U8, (U8, Any val))) =>
    _out.print("nested " + t._1.string() + " " + t._2._1.string())

  be take_alias(t: (U8, _AB18Param)) =>
    _out.print("nested alias " + t._1.string() + " " + t._2._1.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB18Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let r = AB18Receiver(sink)
    r.take((U8(9), AB18Make.union()))
    r.take_alias((U8(8), AB18MakeAlias()))
    let exp: String = "nested 9 1\nnested alias 8 2\n"
    r._sync(sink, exp, runner, idx)

primitive AB19Make
  fun union(first: Bool): ((U8, String val) | (U8, Array[U8] val)) =>
    if first then (1, "a") else (2, recover val Array[U8] end) end

primitive AB19P1
  fun string(): String => "P1"

primitive AB19P2
  fun string(): String => "P2"

type _AB19Union is ((U8, String val) | (U8, Array[U8] val))
type _AB19Param is (U8, Any val)

primitive AB19MakeAlias
  fun apply(): _AB19Union => (4, "d")

primitive AB19MakeWidened
  fun apply(): ((U8, String val) | (U16, String val)) => (U16(5), "e")

primitive AB19MakeNumber
  fun apply(): ((U8, U32) | (U8, String val)) => (6, U32(7))

primitive AB19MakePrimitive
  fun apply(): ((U8, AB19P1) | (U8, AB19P2)) =>
    (3, AB19P2)

actor AB19Receiver
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be take(t: (U8, Any val)) =>
    _out.print("union " + t._1.string())

  be take_alias(t: _AB19Param) =>
    _out.print("alias " + t._1.string())

  be take_widened(t: ((U8 | U16), String val)) =>
    _out.print("widened " + t._1.string() + t._2)

  be take_primitive(t: (U8, (AB19P1 | AB19P2))) =>
    _out.print("primitive " + t._1.string() + " " + t._2.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class AB19Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let r = AB19Receiver(sink)
    r.take(AB19Make.union(true))
    r.take(AB19Make.union(false))
    r.take_alias(AB19MakeAlias())
    r.take(AB19MakeAlias())
    r.take_widened(AB19MakeWidened())
    r.take(AB19MakeNumber())
    r.take_primitive(AB19MakePrimitive())
    let exp: String =
      "union 1\nunion 2\nalias 4\nunion 4\nwidened 5e\nunion 6\n" +
      "primitive 3 P2\n"
    r._sync(sink, exp, runner, idx)

trait tag AB20T
  be f(p: ((AB20E1, AB20E1) | (AB20E1, AB20E2)))

actor AB20C is AB20T
  let _out: OutStream

  new create(out: OutStream) =>
    _out = out

  be f(p: ((AB20E1 | AB20C), (AB20E1 | AB20E2))) =>
    _out.print(
      match p._1
      | let e: AB20E1 => "E1"
      | let c: AB20C => "C"
      end)
    _out.print(
      match p._2
      | let e: AB20E1 => "E1"
      | let e: AB20E2 => "E2"
      end)

  be _sync(cb: {()} val) => cb()

actor AB20D is AB20T
  be f(p: ((AB20E1, AB20E1) | (AB20E1, AB20E2))) => None
  be _sync(cb: {()} val) => cb()

actor AB20E1
actor AB20E2

// Do not reorder: call go before d.f so ponyc reaches AB20T.f before
// AB20C.f's parameter type.
actor AB20Main
  let _sink: _LineSink
  let _exp: String
  let _runner: _Runner
  let _idx: USize
  var _pending: USize = 2

  new create(runner: _Runner, idx: USize) =>
    _sink = _LineSink
    _exp = "E1\nE2\n"
    _runner = runner
    _idx = idx
    let me: AB20Main tag = this
    let c = AB20C(_sink)
    go((c, AB20E1))
    let d_act = AB20D
    let d: AB20T = d_act
    d.f((AB20E1, AB20E1))
    c._sync({() => me._actor_done()})
    d_act._sync({() => me._actor_done()})

  be _actor_done() =>
    if _pending == 0 then
      _runner.late_error(_idx, "unexpected extra message")
      return
    end
    _pending = _pending - 1
    if _pending == 0 then
      _sink.finish(_exp, _runner, _idx)
    end

  fun go(p: ((AB20E1 | AB20C), (AB20E1 | AB20E2))) =>
    match p._1
    | let c: AB20C =>
      let t: AB20T = c
      t.f((AB20E1, AB20E2))
    end

class val AB21Foo

trait val AB21T1
  fun one(p: (String, U8)): String
  fun nested(a: U8, p: ((String, U8), U8)): String
  fun same(p: (String, U8)): String

trait val AB21T2
  fun one(p: (AB21Foo, U8)): String
  fun nested(a: U8, p: ((AB21Foo, U8), U8)): String
  fun same(p: (AB21Foo, U8)): String

class val AB21C is (AB21T1 & AB21T2)
  fun one(p: Any val): String => AB21Name(p)
  fun nested(a: U8, p: (Any val, U8)): String =>
    a.string() + " " + AB21Name(p._1) + " " + p._2.string()
  fun same(p: (Any val, U8)): String => AB21Name(p)

trait tag AB21B1
  be one(p: (String, U8))
  be same(p: (String, U8))

trait tag AB21B2
  be one(p: (AB21Foo, U8))
  be same(p: (AB21Foo, U8))

actor AB21A is (AB21B1 & AB21B2)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be one(p: Any val) => _out.print(AB21Name(p))
  be same(p: ((String | AB21Foo), U8)) => _out.print(AB21Name(p))

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

trait val AB21G[X: Any val]
  fun f(x: X): String

class val AB21H is (AB21G[(String, U8)] & AB21G[(AB21Foo, U8)])
  fun f(x: Any val): String => AB21Name(x)

primitive AB21Name
  fun apply(p: Any val): String =>
    match p
    | (let s: String, let n: U8) => "string " + s + " " + n.string()
    | (let f: AB21Foo, let n: U8) => "foo " + n.string()
    else
      "?"
    end

class AB21Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let t1: AB21T1 = AB21C
    let t2: AB21T2 = AB21C
    sink.print(t1.one(("a", 1)))
    sink.print(t2.one((AB21Foo, 2)))
    sink.print(t1.nested(3, (("b", 4), 5)))
    sink.print(t2.nested(6, ((AB21Foo, 7), 8)))
    sink.print(t1.same(("d", 11)))
    sink.print(t2.same((AB21Foo, 12)))

    let g1: AB21G[(String, U8)] = AB21H
    let g2: AB21G[(AB21Foo, U8)] = AB21H
    sink.print(g1.f(("e", 13)))
    sink.print(g2.f((AB21Foo, 14)))

    let l = {(p: Any val): String => AB21Name(p) } val
    let l1: {((String, U8)): String} val = l
    let l2: {((AB21Foo, U8)): String} val = l
    sink.print(l1(("f", 15)))
    sink.print(l2((AB21Foo, 16)))

    let a = AB21A(sink)
    let b1: AB21B1 = a
    let b2: AB21B2 = a
    b1.one(("c", 9))
    b2.one((AB21Foo, 10))
    b1.same(("g", 17))
    b2.same((AB21Foo, 18))
    let exp: String =
      "string a 1\nfoo 2\n3 string b 4 5\n6 foo 7 8\nstring d 11\nfoo 12\n" +
      "string e 13\nfoo 14\nstring f 15\nfoo 16\nstring c 9\nfoo 10\n" +
      "string g 17\nfoo 18\n"
    a._sync(sink, exp, runner, idx)

actor AB22Printer[A]
  let _gate: AB22Gate
  new create(gate: AB22Gate) => _gate = gate
  be print(s: String) => _gate.print(s + ":" + AB22Describe(AB22Tag[A]))

class val AB22Tag[A]
  new val create() => None

interface AB22HasSt
  fun box st(): AB22Printer[this->String ref]

class AB22C
  let _gate: AB22Gate
  new create(gate: AB22Gate) => _gate = gate
  fun box st(): AB22Printer[this->String ref] =>
    AB22Printer[this->String ref](_gate)

  fun box cap_tag(): AB22Tag[this->String ref] =>
    AB22Tag[this->String ref]

class AB22D
  let _gate: AB22Gate
  new create(gate: AB22Gate) => _gate = gate
  new trn create_trn(gate: AB22Gate) => _gate = gate
  fun box st(): AB22Printer[this->String ref] =>
    AB22Printer[this->String ref](_gate)

  fun box cap_tag(): AB22Tag[this->String ref] =>
    AB22Tag[this->String ref]

primitive AB22Describe
  fun apply(x: Any val): String =>
    match x
    | let _: AB22Tag[String ref] => "ref"
    | let _: AB22Tag[String val] => "val"
    | let _: AB22Tag[String box] => "box"
    else
      "other"
    end

class AB22TrnMixed
  new trn create() => None
  fun box f[T: Any val](out: Array[String] ref) =>
    out.push("trn:" + AB22Describe(AB22Tag[this->String ref]))

class AB22BoxMixed
  new ref create() => None
  fun box f[T: Any val](out: Array[String] ref) =>
    out.push("box:" + AB22Describe(AB22Tag[this->String ref]))

class AB22Outer
  let _gate: AB22Gate
  let _c: AB22C ref
  let _d_trn: AB22D trn
  let _d_ref: AB22D ref

  new create(gate: AB22Gate) =>
    _gate = gate
    _c = AB22C(gate)
    _d_trn = AB22D.create_trn(gate)
    _d_ref = AB22D(gate)

  new val create_val(gate: AB22Gate) =>
    _gate = gate
    _c = AB22C(gate)
    _d_trn = AB22D.create_trn(gate)
    _d_ref = AB22D(gate)

  fun box open_ref_trn_union(use_c: Bool): String =>
    AB22Describe(
      (if use_c then _c else AB22D.create_trn(_gate) end).cap_tag())

  fun box open_trn_union(use_trn: Bool): String =>
    AB22Describe((if use_trn then _d_trn else _d_ref end).cap_tag())

  fun box open_ref_val_dispatch(use_c: Bool, d_val: AB22D val, tag_msg: String)
  =>
    (if use_c then _c else d_val end).st().print(tag_msg)

primitive AB22Caller
  fun union_bound[A: (AB22C ref | AB22D val)](
    x: A,
    p: AB22Printer[String box],
    tag_msg: String)
  =>
    x.st().print(tag_msg)
    let _ = p

  fun read_bound[A: AB22HasSt #read](x: A, tag_msg: String) =>
    x.st().print(tag_msg)

  fun two_origins[T: AB22Outer #read, U: AB22Outer #read](
    x: (T->AB22D trn | U->AB22D trn))
    : String
  =>
    AB22Describe(x.cap_tag())

  fun mixed_chain(use_trn: Bool, log: Array[String] ref) =>
    let _ = (if use_trn then AB22TrnMixed else AB22BoxMixed end).>f[U8](log)

actor AB22Gate
  let _sink: _LineSink
  let _runner: _Runner
  let _idx: USize
  var _seen_mask: U32 = 0
  var _sync_ready: Bool = false
  var _failed: Bool = false
  var _finished: Bool = false
  var _exp: String = ""

  new create(sink: _LineSink, runner: _Runner, idx: USize) =>
    _sink = sink
    _runner = runner
    _idx = idx

  be print(s: String) =>
    match s
    | "union_c:box" => _seen_mask = _seen_mask or (1 << 0)
    | "union_d:box" => _seen_mask = _seen_mask or (1 << 1)
    | "read_c:box" => _seen_mask = _seen_mask or (1 << 2)
    | "read_d:box" => _seen_mask = _seen_mask or (1 << 3)
    | "outer_ref_c:box" => _seen_mask = _seen_mask or (1 << 4)
    | "outer_ref_d:box" => _seen_mask = _seen_mask or (1 << 5)
    | "outer_val_c:val" => _seen_mask = _seen_mask or (1 << 6)
    | "outer_val_d:val" => _seen_mask = _seen_mask or (1 << 7)
    else
      _sink.print("unexpected=" + s)
      _failed = true
    end
    _maybe_finish()

  be ready(exp: String) =>
    _sync_ready = true
    _exp = exp
    _maybe_finish()

  fun ref _maybe_finish() =>
    if (not _finished) and _sync_ready and
      (_failed or (_seen_mask == 0xFF))
    then
      _finished = true
      if not _failed then
        _sink.print("dispatch=ok")
      end
      _sink.finish(_exp, _runner, _idx)
    end

class AB22Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let gate = AB22Gate(sink, runner, idx)
    let c = AB22C(gate)
    let d_val: AB22D val = recover val AB22D(gate) end

    let u_c: (AB22C ref | AB22D val) = c
    let u_d: (AB22C ref | AB22D val) = d_val
    let dummy = AB22Printer[String box](gate)
    AB22Caller.union_bound[(AB22C ref | AB22D val)](u_c, dummy, "union_c")
    AB22Caller.union_bound[(AB22C ref | AB22D val)](u_d, dummy, "union_d")
    AB22Caller.read_bound[(AB22C ref | AB22D val)](u_c, "read_c")
    AB22Caller.read_bound[(AB22C ref | AB22D val)](u_d, "read_d")

    let o_ref = AB22Outer(gate)
    let o_val = AB22Outer.create_val(gate)
    o_ref.open_ref_val_dispatch(true, d_val, "outer_ref_c")
    o_ref.open_ref_val_dispatch(false, d_val, "outer_ref_d")
    o_val.open_ref_val_dispatch(true, d_val, "outer_val_c")
    o_val.open_ref_val_dispatch(false, d_val, "outer_val_d")

    sink.print("ort_ref_t=" + o_ref.open_ref_trn_union(true))
    sink.print("ort_ref_f=" + o_ref.open_ref_trn_union(false))
    sink.print("ort_val_t=" + o_val.open_ref_trn_union(true))
    sink.print("ort_val_f=" + o_val.open_ref_trn_union(false))

    sink.print("ot_ref_t=" + o_ref.open_trn_union(true))
    sink.print("ot_ref_f=" + o_ref.open_trn_union(false))
    sink.print("ot_val_t=" + o_val.open_trn_union(true))
    sink.print("ot_val_f=" + o_val.open_trn_union(false))
    let d_trn: AB22D trn = AB22D.create_trn(gate)
    let dv: AB22D val = d_val
    sink.print(
      "to_vv=" +
      AB22Caller.two_origins[AB22Outer val, AB22Outer val](dv))
    sink.print(
      "to_vr_t=" +
      AB22Caller.two_origins[AB22Outer val, AB22Outer ref](consume d_trn))
    sink.print(
      "to_vr_v=" +
      AB22Caller.two_origins[AB22Outer val, AB22Outer ref](dv))

    let log = Array[String]
    AB22Caller.mixed_chain(true, log)
    AB22Caller.mixed_chain(false, log)
    for item in log.values() do
      sink.print("chain=" + item)
    end

    let exp: String =
      "ort_ref_t=ref\nort_ref_f=ref\nort_val_t=box\nort_val_f=box\n" +
      "ot_ref_t=box\not_ref_f=box\not_val_t=val\not_val_f=val\n" +
      "to_vv=val\nto_vr_t=box\nto_vr_v=box\n" +
      "chain=trn:box\nchain=box:box\ndispatch=ok\n"
    gate.ready(exp)

trait tag AB23Receiver
  be take(a: U8, done: {(U32)} val)

actor AB23First is AB23Receiver
  be take(a: (U8 | None), done: {(U32)} val) =>
    match a
    | let n: U8 => done(n.u32() + 10)
    | None => done(0)
    end

actor AB23Second is AB23Receiver
  be take(a: (U8 | String), done: {(U32)} val) =>
    match a
    | let n: U8 => done(n.u32() + 20)
    | let s: String => done(s.size().u32())
    end

actor AB23Main
  let _runner: _Runner
  let _idx: USize
  let _sink: _LineSink
  var _sum: U32 = 0
  var _replies: U32 = 0

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _idx = idx
    _sink = _LineSink
    let self: AB23Main tag = this
    for r in [as (AB23First | AB23Second): AB23First; AB23Second].values() do
      r.take(1, {(n: U32) => self.reply(n) })
    end

  be reply(n: U32) =>
    _sum = _sum + n
    _replies = _replies + 1

    if _replies == 2 then
      _sink.print("replies " + _sum.string())
      _sink.finish("replies 32\n", _runner, _idx)
    end
