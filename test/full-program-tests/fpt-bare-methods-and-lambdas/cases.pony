use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

type BM01OrTag[A] is (A | U8 tag)
type BM01OpaqueWord is BM01OrTag[U8 tag]

interface BM01Word[A]
  fun @number(a: U32): A

interface BM01OrNone[A]
  fun @number(a: (U32 | None)): (A | None)

class BM01Opaque
  new create() => None
  fun @number(a: (U32 | None)): BM01OpaqueWord => U8(5)

class BM01Readable
  new create() => None
  fun @number(a: (U32 | None)): U8 => 5

primitive BM01Check
  fun as_tag[A, X: BM01OrNone[A] ref](x: X): (Bool, Bool) =>
    (match x.number(None) | let n: U8 tag => n is U8(5) else false end,
      match x.number(1) | let n: U8 tag => n is U8(5) else false end)

  fun as_box[A: Any #read, X: BM01OrNone[A] ref](x: X): (Bool, Bool) =>
    (match x.number(None) | let n: U8 box => n == 5 else false end,
      match x.number(1) | let n: U8 box => n == 5 else false end)

class BM01Main
  new create(runner: _Runner, idx: USize) =>
    (let a, let b) =
      BM01Check.as_tag[BM01OpaqueWord,
        (BM01Word[BM01OpaqueWord] & BM01OrNone[BM01OpaqueWord])](BM01Opaque)

    (let c, let d) = BM01Check.as_box[U8 box,
      (BM01Word[U8] & BM01OrNone[U8 box])](BM01Readable)

    runner.done(
      idx,
      a and b and c and d,
      "a=" + a.string() + " b=" + b.string() + " c=" + c.string() +
      " d=" + d.string())

type BM02Address is @{(Pointer[None] tag): USize}

class BM02Holder
  let _p: Pointer[U8] tag

  new create(p: Pointer[U8] tag) => _p = p

  fun field(f: BM02Address): USize => f(_p)

class BM02ByIftype[A: Any #read]
  new create() => None

  fun lambda(p: Pointer[U8] tag, q: Pointer[U16] tag, f: BM02Address): USize =>
    f(iftype A <: U8 then p else q end)

  fun function(p: Pointer[U8] tag, q: Pointer[U16] tag, r: Pointer[None] tag)
    : USize
  =>
    BM02Main.address(where n = 0,
      p = iftype A <: U8 then p elseif A <: U16 then q else r end)

class BM02Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let bytes: Array[U8] val = [1; 2; 3]
    let words: Array[U16] val = [4; 5; 6]
    let nones: Array[None] val = [None; None]
    let p = bytes.cpointer()
    let q = words.cpointer()
    let r = nones.cpointer()
    let f: BM02Address = @{(p: Pointer[None] tag): USize => p.usize()}

    sink.print("distinct " +
      ((p.usize() != q.usize()) and (q.usize() != r.usize()) and
        (p.usize() != r.usize())).string())

    sink.print("lambda " + (f(p) == p.usize()).string())
    sink.print("function " + (address(0, q) == q.usize()).string())
    sink.print("field " + (BM02Holder(p).field(f) == p.usize()).string())

    sink.print("lambda then " +
      (BM02ByIftype[U8].lambda(p, q, f) == p.usize()).string())
    sink.print("lambda else " +
      (BM02ByIftype[U32].lambda(p, q, f) == q.usize()).string())
    sink.print("function then " +
      (BM02ByIftype[U8].function(p, q, r) == p.usize()).string())
    sink.print("function elseif " +
      (BM02ByIftype[U16].function(p, q, r) == q.usize()).string())
    sink.print("function else " +
      (BM02ByIftype[U32].function(p, q, r) == r.usize()).string())

    let exp: String =
      "distinct true\nlambda true\nfunction true\nfield true\n" +
      "lambda then true\nlambda else true\nfunction then true\n" +
      "function elseif true\nfunction else true\n"
    sink.finish(exp, runner, idx)
  fun @address(n: U8, p: Pointer[None] tag): USize => p.usize()

actor BM03Main
  new create(runner: _Runner, idx: USize) =>
    let lbd = @{(s: String): I32 => try s.u8()?.i32() else -1 end}

    let ok = (foo("12") == 12) and (foo("x") == -1) and
      (lbd("12") == 12) and (lbd("x") == -1)
    runner.done(idx, ok, "bare error handling failed")

  fun @foo(s: String): I32 =>
    try s.u8()?.i32() else -1 end

actor BM04Main
  new create(runner: _Runner, idx: USize) =>
    let prev = @pony_get_exitcode()
    foo(42)
    let ok = (prev != 99) and (@pony_get_exitcode() == 99)
    @pony_exitcode(prev)
    runner.done(idx, ok, "foo(42) did not set sentinel")

  fun @foo(x: USize) =>
    if x == 42 then
      @pony_exitcode(99)
    end

actor BM05Main
  var _called: Bool = false

  new create(runner: _Runner, idx: USize) =>
    foo().bar()
    runner.done(idx, _called, "receiver side effect did not run")

  fun ref foo(): BM05Main =>
    _called = true
    this

  fun @bar() =>
    None

trait val BM06Shape
  new val create()
  fun @sides(): U64 => 0
  fun @scale(x: U8): (U64 | None) => None
  fun @same[X: Any val](x: X): X => x
  fun @apply(x: U64): U64 => x
  fun @add(x: U64): U64 => x
  fun @update(i: U64, value: U64): U64 => i + value
  fun @offset(x: U64 = 5): U64 => x

class val BM06Triangle is BM06Shape
  new val create() => None
  fun @sides(): U64 => 3
  fun @scale(x: (U8 | U16)): U64 =>
    match x
    | let n: U8 => n.u64() * 3
    | let n: U16 => n.u64() * 300
    end
  fun @offset(x: U64 = 6): U64 => x + 10

class val BM06Square is BM06Shape
  new val create() => None
  fun @sides(): U64 => 4
  fun @scale(x: U8): None => None
  fun @apply(x: U64): U64 => x + 40
  fun @add(x: U64): U64 => x + 400

class val BM06Plain is BM06Shape
  new val create() => None

class BM06Counter
  var count: U64 = 0

type BM06Id[X: Any val] is X

class BM06Holder[A: BM06Shape]
  let _a: A = A.create()
  let _id: BM06Id[A] = A.create()

  fun fields(): U64 =>
    let f = _a~sides()
    let g = _id~sides()
    (f() * 10) + g()

primitive BM06Calls[A: BM06Shape]
  fun direct(): U64 => A.sides()

  fun of_type(): U64 =>
    let f = A~sides()
    f()

  fun of_value(a: A): U64 =>
    let f = a~sides()
    f()

  fun in_lambda(): U64 => {(): U64 => A.sides()}()

  fun scale_direct(): U64 => _number(A.scale(2))

  fun scale_partial(): U64 =>
    let f = A~scale()
    _number(f(2))

  fun scale_partial_value(a: A): U64 =>
    let f = a~scale()
    _number(f(2))

  fun generic(): U64 =>
    let f = A~same[U64]()
    f(6) + A.same[U64](1)

  fun sugar_apply(): U64 => A(2)

  fun sugar_add(): U64 => A + 2

  fun sugar_update(): U64 => A(3) = 4

  fun default_argument(): U64 =>
    A.offset()

  fun default_argument_partial(): U64 =>
    let f = A~offset()
    f()

  fun nested[B: A](): U64 =>
    let f = B~sides()
    (f() * 10) + B.sides()

  fun in_iftype(a: A): U64 =>
    iftype A <: BM06Triangle then
      let f = A~scale()
      let g = a~scale()
      _number(f(1)) + g(U16(1))
    else
      0
    end

  fun evaluated_once(a: A): U64 =>
    let counter: BM06Counter = BM06Counter
    let f = _count(counter, a)~sides()
    f()
    f()
    counter.count

  fun _count(counter: BM06Counter, a: A): A =>
    counter.count = counter.count + 1
    a

  fun _number(x: (U64 | None)): U64 =>
    match x
    | let n: U64 => n
    | None => 99
    end

class BM06Main
  var _check: I32 = 0
  var _fail: String = ""

  new create(runner: _Runner, idx: USize) =>
    check[BM06Triangle](BM06Triangle, 3, 6, 2, 2, 303, 16)
    check[BM06Square](BM06Square, 4, 99, 42, 402, 0, 5)
    check[BM06Plain](BM06Plain, 0, 99, 2, 2, 0, 5)
    runner.done(idx, _fail.size() == 0, _fail)

  fun ref check[A: BM06Shape](a: A, sides: U64, scaled: U64, applied: U64,
    added: U64, in_iftype: U64, offset: U64)
  =>
    expect(sides, BM06Calls[A].direct())
    expect(sides, BM06Calls[A].of_type())
    expect(sides, BM06Calls[A].of_value(a))
    expect(sides, BM06Calls[A].in_lambda())
    expect(sides * 11, BM06Calls[A].nested[A]())
    expect(sides * 11, BM06Holder[A].fields())
    expect(scaled, BM06Calls[A].scale_direct())
    expect(scaled, BM06Calls[A].scale_partial())
    expect(scaled, BM06Calls[A].scale_partial_value(a))
    expect(7, BM06Calls[A].generic())
    expect(applied, BM06Calls[A].sugar_apply())
    expect(added, BM06Calls[A].sugar_add())
    expect(in_iftype, BM06Calls[A].in_iftype(a))
    expect(1, BM06Calls[A].evaluated_once(a))
    expect(7, BM06Calls[A].sugar_update())
    expect(offset, BM06Calls[A].default_argument())
    expect(offset, BM06Calls[A].default_argument_partial())

  fun ref expect(expected: U64, actual: U64) =>
    _check = _check + 1
    if (expected != actual) and (_fail.size() == 0) then
      _fail = "check " + _check.string() + ": expected " +
        expected.string() + ", got " + actual.string()
    end

class BM07C
  new create() =>
    @pony_exitcode(99)

  fun @foo() =>
    None

class BM07Main
  new create(runner: _Runner, idx: USize) =>
    let prev = @pony_get_exitcode()
    BM07C.foo()
    let ok = (prev != 99) and (@pony_get_exitcode() != 99)
    @pony_exitcode(prev)
    runner.done(idx, ok, "BM07C.create was called")

actor BM08Main
  new create(runner: _Runner, idx: USize) =>
    let cb = this~foo()
    let sum = cb(Pointer[U8].create(), 1) + cb(Pointer[U32].create(), 1)
    runner.done(idx, sum == 2, "sum=" + sum.string() + " expected=2")

  fun @foo(p: Pointer[None], n: I32): I32 => n

class BM09Main
  new create(runner: _Runner, idx: USize) =>
    let prev = @pony_get_exitcode()
    let lbd = @{(x: USize) =>
      if x == 42 then
        @pony_exitcode(99)
      end
    }
    lbd(42)
    let ok = (prev != 99) and (@pony_get_exitcode() == 99)
    @pony_exitcode(prev)
    runner.done(idx, ok, "lbd(42) did not set sentinel")

trait val BM10T1
trait val BM10T2 is BM10T1
class val BM10C is BM10T2

class BM10Box
  var n: U32 = 8

primitive BM10Callbacks
  fun @number(f: @{(U32): U32}): U32 => f(5)
  fun @maybe(f: @{((U32 | None)): U32}): U32 => f(None)

interface val BM10HasCallback
  fun callback_bm10(): @{(String): Any val}

class val BM10Exact
  fun callback_bm10(): @{(String): Any val} => @{(s: String): Any val => s}

class val BM10Narrower
  fun callback_bm10(): @{(String): String} => @{(s: String): String => s}

primitive BM10Pick
  fun apply(first: Bool): @{(BM10T2): U32} =>
    if first then
      @{(x: BM10T2): U32 => 1}
    else
      @{(x: (BM10T1 & BM10T2)): U32 => 2}
    end

class BM10Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let add: @{(U32): U32} = @{(x: U32): U32 => x + 1}
    let unwrap = @{(x: (U32 | None)): U32 =>
      match x
      | let n: U32 => n
      | None => 0
      end
    }
    sink.print("locals: " + add(5).string() + " " + unwrap(7).string())

    let number = @{(x: U32, s: String): U32 => x}
    let maybe: @{(U32, String): (U32 | None)} =
      @{(x: U32, s: String): (U32 | None) => None}
    sink.print("results: " + number(3, "").string() + " " +
      match maybe(4, "")
      | let n: U32 => n.string()
      | None => "none"
      end)

    sink.print("callbacks: " +
      BM10Callbacks.number(@{(x: U32): U32 => x + 1}).string() + " " +
      BM10Callbacks.maybe(@{(x: (U32 | None)): U32 =>
        match x
        | let n: U32 => n
        | None => 9
        end
      }).string())

    let pair: @{((U32, (BM10T1 & BM10T2))): U32} =
      @{(p: (U32, BM10T2)): U32 => p._1}
    let boxed: @{((BM10Box ref | BM10Box box)): U32} =
      @{(b: (BM10Box box | BM10Box ref)): U32 => b.n}
    sink.print("equivalent: " + pair((3, BM10C)).string() + " " +
      boxed(BM10Box).string())

    sink.print("branches: " + BM10Pick(true)(BM10C).string() + " " +
      BM10Pick(false)(BM10C).string())

    for x in [as Any val: BM10Exact; BM10Narrower].values() do
      match x
      | let h: BM10HasCallback => sink.print("match: yes")
      else
        sink.print("match: no")
      end
    end
    let exp: String =
      "locals: 6 7\nresults: 3 none\ncallbacks: 6 9\nequivalent: 3 8\n" +
      "branches: 1 2\nmatch: yes\nmatch: no\n"
    sink.finish(exp, runner, idx)

class BM11Main
  new create(runner: _Runner, idx: USize) =>
    let cb = @{(p: Pointer[None], n: I32): I32 => n}
    let sum = cb(Pointer[U8].create(), 1) + cb(Pointer[U32].create(), 1)
    runner.done(idx, sum == 2, "sum=" + sum.string() + " expected=2")

trait BM12T
  fun @f(a: U8, b: U32): Any val

class val BM12C is BM12T
  fun @f(a: U8, b: U32): (BM12C val, U8) => (BM12C, a + b.u8())

class val BM12D is BM12T
  fun @f(a: U8, b: U32): U64 => 3

// Do not reorder: call go before d.f so ponyc reaches BM12T.f before
// BM12C.f's result type.
class BM12Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    go(sink, (BM12C, 7))
    let d: BM12T val = BM12D
    d.f(1, 2)
    let exp: String = "tuple 7\n"
    sink.finish(exp, runner, idx)

  fun go(out: OutStream, p: (BM12C val, U8)) =>
    let c: BM12T val = p._1
    match c.f(3, 4)
    | (let x: BM12C val, let n: U8) => out.print("tuple " + n.string())
    else
      out.print("wrong")
    end

trait val BM13Ordinary
  fun f(x: U8): U8

trait val BM13Bare
  fun @f(x: U8): U8

class val BM13OnlyOrdinary is BM13Ordinary
  let _y: U8 = 1
  fun f(x: U8): U8 => x + _y

class val BM13OnlyBare is BM13Bare
  fun @f(x: U8): U8 => x + 10

class val BM13InUnion is BM13Bare
  fun @f(x: U8): U8 => x + 20

trait val BM13Generic
  fun g[T: Any val](x: T): U8

trait val BM13NotGeneric
  fun g(x: U8): U8

class val BM13OnlyGeneric is BM13Generic
  fun g[T: Any val](x: T): U8 => 3

primitive BM13Call
  fun bare_first(x: ((BM13Bare & BM13Ordinary) | None)): U8 =>
    match x
    | let y: (BM13Bare & BM13Ordinary) =>
      BM13InGeneric.bare[(BM13Bare & BM13Ordinary)](y)
    else
      0
    end

  fun ordinary_first(x: ((BM13Ordinary & BM13Bare) | None)): U8 =>
    match x
    | let y: (BM13Ordinary & BM13Bare) =>
      BM13InGeneric.ordinary[(BM13Ordinary & BM13Bare)](y)
    else
      0
    end

  fun union(x: ((BM13Bare & BM13Ordinary) | BM13InUnion)): U8 =>
    BM13InGeneric.bare[((BM13Bare & BM13Ordinary) | BM13InUnion)](x)

  fun not_generic(x: ((BM13NotGeneric & BM13Generic) | None)): U8 =>
    match x
    | let y: (BM13NotGeneric & BM13Generic) =>
      BM13InGeneric.not_generic[(BM13NotGeneric & BM13Generic)](y)
    else
      0
    end

primitive BM13InGeneric
  fun bare[X: BM13Bare](x: X): U8 => x.f(1)
  fun ordinary[X: BM13Ordinary](x: X): U8 => x.f(1)
  fun not_generic[X: BM13NotGeneric](x: X): U8 => x.g(1)

class BM13Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print(BM13Call.bare_first(None).string())
    sink.print(BM13Call.ordinary_first(None).string())
    sink.print(BM13Call.union(BM13InUnion).string())
    sink.print(BM13Call.not_generic(None).string())

    let ordinary: BM13Ordinary = BM13OnlyOrdinary
    let bare: BM13Bare = BM13OnlyBare
    let generic: BM13Generic = BM13OnlyGeneric
    sink.print(ordinary.f(1).string())
    sink.print(bare.f(1).string())
    sink.print(generic.g[U8](9).string())

    let b: BM13OnlyBare = BM13OnlyBare
    sink.print(BM13InGeneric.bare[((BM13Bare & BM13Ordinary) |
      BM13OnlyBare)](b).string())
    sink.print(BM13InGeneric.bare[((BM13Ordinary & BM13Bare) |
      BM13OnlyBare)](b).string())
    let o: BM13OnlyOrdinary = BM13OnlyOrdinary
    sink.print(
      BM13InGeneric.ordinary[((BM13Bare & BM13Ordinary) |
        BM13OnlyOrdinary)](o).string())
    sink.print(
      BM13InGeneric.ordinary[((BM13Ordinary & BM13Bare) |
        BM13OnlyOrdinary)](o).string())
    let exp: String = "0\n0\n21\n0\n2\n11\n3\n11\n11\n2\n2\n"
    sink.finish(exp, runner, idx)

class BM14S1
class BM14S2
class BM14List[A: #any*]

interface BM14Source[X: #any*]
  fun ref make_bm14(): BM14List[X]

class BM14Makes1
  fun ref make_bm14(): BM14List[BM14S1 iso^] => BM14List[BM14S1 iso^]

class BM14Makes2
  fun ref make_bm14(): BM14List[BM14S2 iso^] => BM14List[BM14S2 iso^]

class BM14Other

interface BM14TakesOther
  fun @f[B: BM14Other ref](): U32

interface BM14TakesSource[X: #any*]
  fun @f[B: BM14Source[X] ref](): U32
  fun g_bm14(): String

class BM14Both[X: #any*] is (BM14TakesSource[X] & BM14TakesOther)
  fun @f[B: (BM14Source[X] ref | BM14Other ref)](): U32 => 7
  fun g_bm14(): String => "Both"

class BM14OnlyOther is BM14TakesOther
  fun @f[B: BM14Other ref](): U32 => 1

class BM14OnlySource[X: #any*] is BM14TakesSource[X]
  fun @f[B: BM14Source[X] ref](): U32 => 2
  fun g_bm14(): String => "OnlySource"

primitive BM14Uses[X: #any*]
  fun apply(out: OutStream) =>
    let other: BM14TakesOther = BM14OnlyOther
    let both: (BM14TakesSource[X] & BM14TakesOther) = BM14Both[X]
    let source: BM14TakesSource[X] = BM14OnlySource[X]
    out.print(both.g_bm14() + " " + source.g_bm14())

primitive BM14Calls[X: #any*, B: BM14Source[X] ref]
  fun apply(out: OutStream) =>
    let both: (BM14TakesSource[X] & BM14TakesOther) = BM14Both[X]
    out.print(both.f[B]().string())

// Do not reorder: keep BM14Uses[BM14S1 iso] before BM14Calls[BM14S1 iso^]
// and BM14Calls[BM14S2 iso^] before BM14Uses[BM14S2 iso] so ponyc reaches
// the iso and iso^ instantiations in both orders.
class BM14Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    BM14Uses[BM14S1 iso](sink)
    BM14Calls[BM14S1 iso^, BM14Makes1 ref](sink)
    BM14Calls[BM14S2 iso^, BM14Makes2 ref](sink)
    BM14Uses[BM14S2 iso](sink)
    let exp: String = "Both OnlySource\n7\n7\nBoth OnlySource\n"
    sink.finish(exp, runner, idx)

class BM15X

trait BM15TakesTag
  fun @f[B: BM15X tag](): U32

trait BM15Other
  fun g(): U32

class BM15Both is (BM15TakesTag & BM15Other)
  fun @f[B: BM15X tag](): U32 => 7
  fun g(): U32 => 0

class BM15Calls
  fun val_view[A: BM15X iso](both: (BM15TakesTag & BM15Other)): U32 =>
    both.f[val->A!]()

  fun this_view[A: BM15X iso](both: (BM15TakesTag & BM15Other)): U32 =>
    both.f[this->A!]()

class BM15Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let calls: BM15Calls val = recover BM15Calls end
    sink.print(calls.val_view[BM15X iso](BM15Both).string())
    sink.print(calls.this_view[BM15X iso](BM15Both).string())
    let exp: String = "7\n7\n"
    sink.finish(exp, runner, idx)

interface BM16A1
  fun @m(x: U8): U8
  fun box one_bm16() => None

interface BM16B1
  fun box two_bm16() => None

class BM16C1
  new create() => None
  fun @m(x: U8): U8 => x + 1
  fun box one_bm16() => None
  fun box two_bm16() => None

primitive BM16P1
  fun f(x: (BM16B1 ref & BM16A1 ref)): U8 => x.m(1)

interface BM16A2
  fun @m(x: U8): U8
  fun box one_bm16() => None

interface BM16B2
  fun @m(x: U8): U8
  fun box two_bm16() => None

class BM16C2
  new create() => None
  fun @m(x: U8): U8 => x + 1
  fun box one_bm16() => None
  fun box two_bm16() => None

primitive BM16P2
  fun f(x: (BM16A2 val & BM16B2 val)): U8 => x.m(1)

class BM16Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print(BM16P1.f(BM16C1).string())
    sink.print(BM16P2.f(recover val BM16C2 end).string())
    let exp: String = "2\n2\n"
    sink.finish(exp, runner, idx)

trait val BM17Special

class val BM17P1 is BM17Special
  new val create() => None

class val BM17P2
  new val create() => None

type BM17Both is (BM17Wide & BM17Narrow)

interface BM17Wide
  fun @wide(a: (U32 | None)): (U32 | None)
  fun @generic[T: BM17P1](a: (U32 | None)): (U32 | None)
  fun @tuple(a: (U32, (U32 | None))): (U32, (U32 | None))
  fun @none(a: (U32 | None), log: Array[U32] ref): None
  fun @named[T: BM17P1](first: U32): U32
  fun @maybe(a: U32): None
  fun @narrowed[T: Any val](a: U32): (U32 | None)

interface BM17Narrow
  fun @wide(a: U32): U32
  fun @generic[T: BM17P2](a: U32): U32
  fun @tuple(a: (U32, U32)): (U32, U32)
  fun @none(a: U32, log: Array[U32] ref): None
  fun @named[T: BM17P2](second: U32): U32
  fun @maybe(a: U32): (U32 | None)
  fun @narrowed[T: BM17Special](a: U32): (U32 | String)

interface BM17Constructable
  new ref create()

trait BM17Other

class BM17Object is BM17Other
  new create() => None

  fun @wide(a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 1
    else
      0
    end

  fun @generic[T: Any val](a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 2
    else
      0
    end

  fun @tuple(a: (U32, (U32 | None))): (U32, U32) =>
    match a._2
    | let n: U32 => (n, a._1)
    else
      (0, a._1)
    end

  fun @none(a: (U32 | None), log: Array[U32] ref): None =>
    match a
    | let n: U32 => log.push(n)
    else
      log.push(0)
    end

  fun @named[T: Any val](first: U32): U32 =>
    first

  fun @maybe(a: U32): None =>
    None

  fun @narrowed[T: Any val](a: U32): U32 =>
    a + 3

class BM17OnlyNarrow
  new create() => None
  fun @wide(a: U32): U32 => a + 100
  fun @generic[T: BM17P2](a: U32): U32 => a + 200
  fun @tuple(a: (U32, U32)): (U32, U32) => a
  fun @none(a: U32, log: Array[U32] ref): None => log.push(a)
  fun @named[T: BM17P2](second: U32): U32 => second
  fun @maybe(a: U32): U32 => a
  fun @narrowed[T: Any val](a: U32): U32 => a

primitive BM17Check
  fun narrow[X: BM17Narrow ref](x: X): String =>
    (let a, let b) = x.tuple((3, 4))
    let log = Array[U32]
    x.none(6, log)
    " ".join([
      x.wide(10).string()
      x.generic[BM17P2](20).string()
      a.string()
      b.string()
      _string(x.maybe(1))
      " ".join(log.values())
    ].values())

  fun wide[X: BM17Wide ref](x: X): String =>
    (let a, let b) = x.tuple((3, None))
    let log = Array[U32]
    x.none(None, log)
    x.maybe(1)
    " ".join([
      _string(x.wide(None))
      _string(x.generic[BM17P1](20))
      a.string()
      _string(b)
      " ".join(log.values())
    ].values())

  fun direct(x: (BM17Wide & BM17Narrow), y: (BM17Narrow & BM17Wide)): String =>
    " ".join([
      _string(x.generic[BM17P1](1))
      _string(x.generic[BM17P2](2))
      _string(y.generic[BM17P1](3))
      _string(y.generic[BM17P2](4))
    ].values())

  fun passed_on[T: BM17P2](x: BM17Both): U32 =>
    x.generic[T](5)

  fun named(x: (BM17Wide & BM17Narrow), y: (BM17Narrow & BM17Wide)): String =>
    " ".join([
      x.named[BM17P1](where first = 1)
      x.named[BM17P2](where second = 2)
      y.named[BM17P1](where first = 3)
      y.named[BM17P2](where second = 4)
    ].values())

  fun partial[X: (BM17Wide ref & BM17Narrow ref & BM17Constructable ref)]()
    : String =>
    let outside = X~generic[BM17P2]()
    let inside =
      iftype X <: BM17Other then
        X~generic[BM17P2]()
      else
        X~generic[BM17P2]()
      end
    " ".join([_string(outside(1)); _string(inside(2))].values())

  fun narrowed[
    X: (BM17Narrow ref & BM17Wide ref & BM17Constructable ref),
    A: Any val
  ](
    x: X)
    : String
  =>
    let one =
      iftype A <: BM17Special then
        X~narrowed[A]()(1)
      end
    let both =
      iftype X <: BM17Other then
        iftype A <: BM17Special then
          X~narrowed[A]()(2)
        end
      end
    let on_value =
      iftype A <: BM17Special then
        x~narrowed[A]()(3)
      end
    " ".join([_string(one); _string(both); _string(on_value)].values())

  fun in_union(x: ((BM17Wide & BM17Narrow) | BM17OnlyNarrow)): U32 =>
    x.wide(5)

  fun in_union_of_alias(x: (BM17Both | BM17OnlyNarrow)): U32 =>
    x.wide(6)

  fun _string(a: (U32 | None)): String =>
    match a
    | let n: U32 => n.string()
    else
      "None"
    end

interface val BM17Make
  new val create()

class val BM17Made is BM17Make
  new val create() => None

interface BM17OrNone
  fun @m[T: Any val](a: (U32 | None)): (U32 | None)

interface BM17JustNumber
  fun @m[T: Any val](a: U32): U32

interface BM17NeedsConcrete
  fun @m[T: BM17Make](a: U32): U32
  fun other_bm17() => None

class BM17First
  new create() => None
  fun other_bm17() => None
  fun @m[T: Any val](a: (U32 | None)): U32 =>
    match a
    | let n: U32 => n + 1
    else
      0
    end

class BM17Second
  new create() => None
  fun other_bm17() => None
  fun @m[T: Any val](a: U32): U32 => a + 10

type BM17EitherUnion is ((BM17OrNone ref & BM17JustNumber ref) | BM17Second ref)

primitive BM17NotConcrete
  fun union_last[Z: (BM17NeedsConcrete ref & BM17EitherUnion)](x: Z): U32 =>
    x.m[BM17Make](1)

  fun union_first[Z: (BM17EitherUnion & BM17NeedsConcrete ref)](x: Z): U32 =>
    x.m[BM17Make](2)

  fun written(x: BM17EitherUnion): U32 =>
    x.m[BM17P2](3)

interface val BM17Named
  fun name_bm17(): String

class val BM17NoName
  new val create() => None

trait BM17WithBody
  fun @length[T: BM17Named](a: T): U32 => a.name_bm17().size().u32()

trait BM17WithoutBody
  fun @length[T: Any val](a: T): (U32 | None)

class BM17OwnBody is (BM17WithBody & BM17WithoutBody)
  new create() => None
  fun @length[T: Any val](a: T): U32 => 9

primitive BM17DefaultBody
  fun direct(x: (BM17WithBody & BM17WithoutBody)): String =>
    _string(x.length[BM17NoName](BM17NoName))

  fun in_generic[X: BM17WithoutBody ref](x: X): String =>
    _string(x.length[BM17NoName](BM17NoName))

  fun _string(a: (U32 | None)): String =>
    match a
    | let n: U32 => n.string()
    | None => "None"
    end

class BM17Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print(BM17Check.narrow[(BM17Wide & BM17Narrow)](BM17Object))
    sink.print(BM17Check.narrow[(BM17Narrow & BM17Wide)](BM17Object))
    sink.print(BM17Check.wide[(BM17Wide & BM17Narrow)](BM17Object))
    sink.print(BM17Check.wide[(BM17Narrow & BM17Wide)](BM17Object))
    sink.print(BM17Check.direct(BM17Object, BM17Object))
    sink.print(BM17Check.named(BM17Object, BM17Object))
    sink.print(BM17Check.partial[BM17Object]())
    sink.print(BM17Check.narrowed[BM17Object, BM17P1](BM17Object))
    sink.print(BM17Check.passed_on[BM17P2](BM17Object).string())
    sink.print(BM17Check.in_union_of_alias(BM17Object).string())
    sink.print(BM17Check.in_union_of_alias(BM17OnlyNarrow).string())
    sink.print(BM17Check.in_union(BM17Object).string())
    sink.print(BM17Check.in_union(BM17OnlyNarrow).string())
    sink.print(BM17NotConcrete.union_last[BM17First](BM17First).string())
    sink.print(BM17NotConcrete.union_last[BM17Second](BM17Second).string())
    sink.print(BM17NotConcrete.union_first[BM17First](BM17First).string())
    sink.print(BM17NotConcrete.union_first[BM17Second](BM17Second).string())
    sink.print(BM17NotConcrete.written(BM17First).string())
    sink.print(BM17NotConcrete.written(BM17Second).string())
    sink.print(BM17DefaultBody.direct(BM17OwnBody))
    sink.print(
      BM17DefaultBody.in_generic[(BM17WithBody & BM17WithoutBody)](BM17OwnBody))
    sink.print(
      BM17DefaultBody.in_generic[(BM17WithoutBody & BM17WithBody)](BM17OwnBody))
    let exp: String =
      "11 22 4 3 None 6\n11 22 4 3 None 6\n0 22 0 3 0\n0 22 0 3 0\n" +
      "3 4 5 6\n1 2 3 4\n3 4\n4 5 6\n7\n7\n106\n6\n105\n2\n11\n3\n12\n4\n" +
      "13\n9\n9\n9\n"
    sink.finish(exp, runner, idx)

interface val BM18Make
  new val create()

interface val BM18Named
  fun name_bm18(): String

trait val BM18NeedsMake
  fun f[A: BM18Make val](): String

trait val BM18TakesAny
  fun f[A: Any val](): String

class val BM18OnlyNeedsMake is BM18NeedsMake
  new val create() => None
  fun f[A: BM18Make val](): String => A.create(); "OnlyNeedsMake"

class val BM18Both is (BM18NeedsMake & BM18TakesAny)
  new val create() => None
  fun f[A: Any val](): String => "Both"

primitive BM18Constructor
  fun apply(out: OutStream) =>
    let only: BM18NeedsMake = BM18OnlyNeedsMake
    let a: (BM18NeedsMake & BM18TakesAny) = BM18Both
    let b: (BM18TakesAny & BM18NeedsMake) = BM18Both
    out.print("constructor: " + a.f[U8]() + " " + b.f[U8]() + " " +
      only.f[BM18Both]())

  fun partial_application(out: OutStream) =>
    let only: BM18NeedsMake = BM18OnlyNeedsMake
    let a: (BM18NeedsMake & BM18TakesAny) = BM18Both
    let g = a~f[U16]()
    out.print("partial application: " + g())

trait val BM18DefaultBody
  fun f[A: BM18Named val](a: A): String => a.name_bm18()

trait val BM18DefaultTakesAny
  fun f[A: Any val](a: A): String

class val BM18DefaultBoth is (BM18DefaultBody & BM18DefaultTakesAny)
  fun f[A: Any val](a: A): String => "DefaultBoth"

primitive BM18Default
  fun apply(out: OutStream) =>
    let a: (BM18DefaultBody & BM18DefaultTakesAny) = BM18DefaultBoth
    out.print("default body: " + a.f[U8](1))

trait val BM18AliasA
  fun f[A: BM18Named val](a: A): String

trait val BM18AliasB
  fun f[A: BM18Named val](a: A): String
  fun b(): U8

trait val BM18AliasC
  fun f[A: Any val](a: A): String

type BM18AliasAB is (BM18AliasA & BM18AliasB)

class val BM18OnlyAliasAB is BM18AliasAB
  fun f[A: BM18Named val](a: A): String => a.name_bm18()
  fun b(): U8 => 1

class val BM18AliasAll is (BM18AliasA & BM18AliasB & BM18AliasC)
  fun f[A: Any val](a: A): String => "AliasAll"
  fun b(): U8 => 2

primitive BM18Alias
  fun apply(out: OutStream) =>
    let only: BM18AliasAB = BM18OnlyAliasAB
    let a: (BM18AliasAB & BM18AliasC) = BM18AliasAll
    out.print("alias: " + a.f[U8](1))

trait val BM18BareNeedsMake
  fun @f[A: BM18Make val](): U32

trait val BM18BareTakesAny
  fun @f[A: Any val](): U32

class val BM18OnlyBareNeedsMake is BM18BareNeedsMake
  fun @f[A: BM18Make val](): U32 => A.create(); 1

class val BM18BareBoth is (BM18BareNeedsMake & BM18BareTakesAny)
  fun @f[A: Any val](): U32 => 2

primitive BM18Bare
  fun apply(out: OutStream) =>
    let only: BM18BareNeedsMake = BM18OnlyBareNeedsMake
    let a: (BM18BareNeedsMake & BM18BareTakesAny) = BM18BareBoth
    out.print("bare: " + a.f[U8]().string())

class BM18Holder[A]
  let _a: A
  new create(a: A) => _a = consume a

trait BM18ViewNeedsName
  fun f[B: BM18Named ref](b: B): String

trait BM18ViewTakesHolder
  fun f[B: BM18Holder[this->String ref] ref](b: B): String

class BM18OnlyViewNeedsName is BM18ViewNeedsName
  fun f[B: BM18Named ref](b: B): String => b.name_bm18()

class BM18ViewBoth is (BM18ViewNeedsName & BM18ViewTakesHolder)
  fun f[B: (BM18Named ref | BM18Holder[this->String ref] ref)](b: B): String =>
    "ViewBoth"

primitive BM18View
  fun apply(out: OutStream) =>
    let only: BM18ViewNeedsName = BM18OnlyViewNeedsName
    let a: (BM18ViewTakesHolder val & BM18ViewNeedsName val) =
      recover val BM18ViewBoth end
    out.print("view: " +
      a.f[BM18Holder[String val] ref](BM18Holder[String val]("")))

trait tag BM18SendNeedsMake
  be f[A: BM18Make val](out: OutStream)

trait tag BM18SendTakesAny
  be f[A: Any val](out: OutStream)

actor BM18OnlySendNeedsMake is BM18SendNeedsMake
  be f[A: BM18Make val](out: OutStream) => A.create()

actor BM18SendBoth is (BM18SendNeedsMake & BM18SendTakesAny)
  be f[A: Any val](out: OutStream) => out.print("behavior: SendBoth")
  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

trait val BM18NestedDefault
  fun f[A: BM18Named val](a: A): String => a.name_bm18()

trait val BM18NestedAbstract
  fun f[A: BM18Named val](a: A): String

trait val BM18NestedTakesAny
  fun f[A: Any val](a: A): String

type BM18NestedAlias is (BM18NestedDefault & BM18NestedAbstract)

class val BM18NestedBoth is (
  BM18NestedDefault & BM18NestedAbstract & BM18NestedTakesAny)
  fun f[A: Any val](a: A): String => "NestedBoth"

interface val BM18NoName
  fun o_bm18(): U8 => 1

type BM18NestedNoMethod is (BM18NestedAbstract & BM18NoName)

class val BM18OnlyNoMethod is BM18NestedAbstract
  fun f[A: BM18Named val](a: A): String => a.name_bm18()
  fun o_bm18(): U8 => 2

class val BM18NoMethodBoth is (BM18NestedAbstract & BM18NestedTakesAny)
  fun f[A: Any val](a: A): String => "NoMethodBoth"
  fun o_bm18(): U8 => 3

primitive BM18Nested
  fun apply(out: OutStream) =>
    let a: (BM18NestedAlias & BM18NestedTakesAny) = BM18NestedBoth
    out.print("nested: " + a.f[U8](1))

  fun no_method(out: OutStream) =>
    let only: BM18NestedNoMethod = BM18OnlyNoMethod
    let a: (BM18NestedNoMethod & BM18NestedTakesAny) = BM18NoMethodBoth
    out.print("no method: " + a.f[U8](1))

type BM18Tree is (U8 | Array[BM18Tree] val)

trait val BM18TreeNeedsName
  fun f[A: BM18Named val](a: A): String

trait val BM18TreeTakesTree
  fun f[A: BM18Tree](a: A): String

class val BM18OnlyTreeNeedsName is BM18TreeNeedsName
  fun f[A: BM18Named val](a: A): String => a.name_bm18()

class val BM18TreeBoth is (BM18TreeNeedsName & BM18TreeTakesTree)
  fun f[A: (BM18Named val | BM18Tree)](a: A): String => "TreeBoth"

primitive BM18RecursiveAlias
  fun apply(out: OutStream) =>
    let only: BM18TreeNeedsName = BM18OnlyTreeNeedsName
    let a: (BM18TreeTakesTree & BM18TreeNeedsName) = BM18TreeBoth
    out.print("recursive alias: " + a.f[U8](1))

class val BM18Four[A: Any val, B: Any val, C: Any val, D: Any val]

type BM18Large0 is U8
type BM18Large1 is BM18Four[BM18Large0, BM18Large0, BM18Large0, BM18Large0]
type BM18Large2 is BM18Four[BM18Large1, BM18Large1, BM18Large1, BM18Large1]
type BM18Large3 is BM18Four[BM18Large2, BM18Large2, BM18Large2, BM18Large2]
type BM18Large4 is BM18Four[BM18Large3, BM18Large3, BM18Large3, BM18Large3]
type BM18Large5 is BM18Four[BM18Large4, BM18Large4, BM18Large4, BM18Large4]
type BM18Large6 is BM18Four[BM18Large5, BM18Large5, BM18Large5, BM18Large5]
type BM18Large7 is BM18Four[BM18Large6, BM18Large6, BM18Large6, BM18Large6]
type BM18Large8 is BM18Four[BM18Large7, BM18Large7, BM18Large7, BM18Large7]
type BM18Large9 is BM18Four[BM18Large8, BM18Large8, BM18Large8, BM18Large8]
type BM18Large10 is BM18Four[BM18Large9, BM18Large9, BM18Large9, BM18Large9]
type BM18Large11 is BM18Four[BM18Large10, BM18Large10, BM18Large10, BM18Large10]
type BM18Large12 is BM18Four[BM18Large11, BM18Large11, BM18Large11, BM18Large11]

trait val BM18LargeNeedsAlias
  fun f[A: BM18Large12](a: A): String

trait val BM18LargeTakesAny
  fun f[A: Any val](a: A): String

class val BM18LargeBoth is (BM18LargeNeedsAlias & BM18LargeTakesAny)
  fun f[A: Any val](a: A): String => "LargeBoth"

primitive BM18LargeAlias
  fun apply(out: OutStream) =>
    let a: (BM18LargeNeedsAlias & BM18LargeTakesAny) = BM18LargeBoth
    out.print("large alias: " + a.f[U8](1))

trait val BM18SecondNeedsName
  fun f[A: Any val, B: BM18Named val](b: B): String

trait val BM18SecondTakesAny
  fun f[A: Any val, B: Any val](b: B): String

class val BM18OnlySecondNeedsName is BM18SecondNeedsName
  fun f[A: Any val, B: BM18Named val](b: B): String => b.name_bm18()

class val BM18SecondBoth is (BM18SecondNeedsName & BM18SecondTakesAny)
  fun f[A: Any val, B: Any val](b: B): String => "SecondBoth"

primitive BM18Second
  fun apply(out: OutStream) =>
    let only: BM18SecondNeedsName = BM18OnlySecondNeedsName
    let a: (BM18SecondNeedsName & BM18SecondTakesAny) = BM18SecondBoth
    out.print("second type argument: " + a.f[U8, U8](1))

class val BM18Wrap[X]
  new val create() => None

type BM18Small is (U8 | U16)

trait val BM18WrapTakesX[X: Any val]
  fun f[A: X](): String

trait val BM18WrapTakesAny
  fun f[A: Any val](): String

class val BM18OnlyWrap is BM18WrapTakesX[BM18Wrap[String iso] val]
  fun f[A: BM18Wrap[String iso] val](): String => A.create(); "OnlyWrap"

class val BM18WrapBoth is (
  BM18WrapTakesX[BM18Wrap[String iso] val] & BM18WrapTakesAny)
  fun f[A: Any val](): String => "WrapBoth"

trait val BM18SmallNeedsWrap
  fun f[A: BM18Wrap[BM18Small] val](): String

class val BM18OnlySmall is BM18SmallNeedsWrap
  fun f[A: BM18Wrap[BM18Small] val](): String => A.create(); "OnlySmall"

class val BM18SmallBoth is (BM18SmallNeedsWrap & BM18WrapTakesAny)
  fun f[A: Any val](): String => "SmallBoth"

trait val BM18DefaultNeedsWrap
  fun f[A: BM18Wrap[String iso] val](): String => A.create(); "DefaultNeedsWrap"

class val BM18DefaultNeedsWrapBoth is (BM18DefaultNeedsWrap & BM18WrapTakesAny)
  fun f[A: Any val](): String => "DefaultNeedsWrapBoth"

primitive BM18ConcreteTypeArgument
  fun union(out: OutStream) =>
    let only: BM18NeedsMake = BM18OnlyNeedsMake
    let a: (BM18NeedsMake & BM18TakesAny) = BM18Both
    out.print("union: " + a.f[(U8 | U16)]() + " " + only.f[BM18Both]())

  fun default_body(out: OutStream) =>
    let a: (BM18DefaultNeedsWrap & BM18WrapTakesAny) = BM18DefaultNeedsWrapBoth
    out.print("default body with constructor: " + a.f[BM18Named]())

  fun only_in_class(out: OutStream) =>
    let only: BM18WrapTakesX[BM18Wrap[String iso] val] = BM18OnlyWrap
    let a: (BM18WrapTakesX[BM18Wrap[String iso] val] & BM18WrapTakesAny) =
      BM18WrapBoth
    out.print("only in class: " + a.f[BM18Named]() + " " +
      only.f[BM18Wrap[String iso] val]())

  fun alias_argument(out: OutStream) =>
    let only: BM18SmallNeedsWrap = BM18OnlySmall
    let a: (BM18SmallNeedsWrap & BM18WrapTakesAny) = BM18SmallBoth
    out.print("alias argument: " + a.f[U8]() + " " +
      only.f[BM18Wrap[BM18Small] val]())

class BM18Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    BM18Constructor(sink)
    BM18Constructor.partial_application(sink)
    BM18Default(sink)
    BM18Alias(sink)
    BM18Bare(sink)
    BM18View(sink)
    BM18Second(sink)
    BM18Nested(sink)
    BM18Nested.no_method(sink)
    BM18ConcreteTypeArgument.union(sink)
    BM18ConcreteTypeArgument.default_body(sink)
    BM18ConcreteTypeArgument.only_in_class(sink)
    BM18ConcreteTypeArgument.alias_argument(sink)
    BM18RecursiveAlias(sink)
    BM18LargeAlias(sink)

    let only: BM18SendNeedsMake = BM18OnlySendNeedsMake
    let sb = BM18SendBoth
    let a: (BM18SendNeedsMake & BM18SendTakesAny) = sb
    a.f[U8](sink)
    let exp: String =
      "constructor: Both Both OnlyNeedsMake\npartial application: Both\n" +
      "default body: DefaultBoth\nalias: AliasAll\nbare: 2\n" +
      "view: ViewBoth\nsecond type argument: SecondBoth\n" +
      "nested: NestedBoth\nno method: NoMethodBoth\n" +
      "union: Both OnlyNeedsMake\n" +
      "default body with constructor: DefaultNeedsWrapBoth\n" +
      "only in class: WrapBoth OnlyWrap\n" +
      "alias argument: SmallBoth OnlySmall\nrecursive alias: TreeBoth\n" +
      "large alias: LargeBoth\nbehavior: SendBoth\n"
    sb._sync(sink, exp, runner, idx)

primitive BM19P
  fun @inc(x: U32, by: U32 = 1): U32 => x + by

class BM19Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let partial: @{(U32, U32): U32} = BM19P~inc()
    let written: @{(U32, U32): U32} = @{(x: U32, by: U32 = 2): U32 => x + by}
    sink.print(partial(1, 2).string())
    sink.print(written(3, 4).string())
    let exp: String = "3\n7\n"
    sink.finish(exp, runner, idx)

trait val _BM20T
  fun @f(a: U32, b: U32 = 1, c: U32 = 1): U32

trait val _BM20V
  fun @f(a: U32, b: U32 = 1, c: U32 = 1): U32

primitive _BM20One is (_BM20T & _BM20V)
  fun @f(a: U32, b: U32 = 2, c: U32 = 3): U32 => (a * 100) + (b * 10) + c

primitive _BM20Two is (_BM20T & _BM20V)
  fun @f(a: U32, b: U32 = 4, c: U32 = 5): U32 => (a * 100) + (b * 10) + c

primitive _BM20Call
  fun param[A: _BM20T #read](t: A): String =>
    t.f(5).string() + " " + t.f(5 where c = 6).string()

class BM20Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    for t in [as _BM20T: _BM20One; _BM20Two].values() do
      sink.print(t.f(5).string() + " " + t.f(5, 7).string() + " "
        + t.f(5 where c = 6).string())
    end
    for t in [as (_BM20T & _BM20V): _BM20One; _BM20Two].values() do
      sink.print(t.f(5).string() + " " + t.f(5 where c = 6).string())
    end
    sink.print(_BM20Call.param[_BM20One](_BM20One) + " " +
      _BM20Call.param[_BM20Two](_BM20Two))
    let exp: String =
      "523 573 526\n545 575 546\n523 526\n545 546\n523 526 545 546\n"
    sink.finish(exp, runner, idx)

interface val BM21I1
  fun f_bm21(a: U8, b: U8): U8

interface val BM21I2
  fun f_bm21(b: U8, a: U8): U8

interface val BM21I1A
  fun apply(a: U8, b: U8): U8

interface val BM21I2A
  fun apply(b: U8, a: U8): U8

interface val BM21Find1
  fun apply(): (BM21I1 | None)

interface val BM21Find2
  fun apply(): (BM21I2 | None)

type BM21T1 is (BM21I1, U8)
type BM21T2 is (BM21I2, U8)

class val BM21C
  new val create() => None
  fun f_bm21(x: U8, y: U8): U8 => (x * 10) + y

struct BM21S[A: Any val]
  let v: U8

  new create(v': U8) => v = v'

primitive BM21Other

class BM21Main
  new create(env: Env, runner: _Runner, idx: USize) =>
    let c = BM21C
    let ok =
      (call_12(c) == 79) and (call_21(c) == 79)
        and (join(env.args.size() > 0, c, c) == 79)
        and is_i1(Array[(BM21I1 | BM21I2)]) and is_i1(Array[(BM21I2 | BM21I1)])
        and is_i1(Array[BM21I1]) and is_i1(Array[BM21I2])
        and is_union(Array[(BM21I1 | BM21I2)]) and
          is_union(Array[(BM21I2 | BM21I1)])
        and is_union(Array[BM21I1]) and is_union(Array[BM21I2])
        and not is_i1(BM21Other) and not is_union(BM21Other)
        and (tuples(c) == 77) and (tuple_aliases(c) == 77)
        and (lambdas(9) == 11)
        and found({()(c) => c}) and found_reversed({()(c) => c})
        and (literals(c) == 79)
        and (words[U8](7, 9, true) == 779) and (words[U8](7, 9, false) == 979)
        and bools[Bool](true, false)
        and (bare(c, true) == 79) and (bare(c, false) == 97)
        and (structs() == 79)
    runner.done(idx, ok, "equivalent-members check failed")

  fun call_12(x: (BM21I1 | BM21I2)): U8 =>
    x.f_bm21(7, 9)

  fun call_21(x: (BM21I2 | BM21I1)): U8 =>
    x.f_bm21(7, 9)

  fun join(first: Bool, x: BM21I1, y: BM21I2): U8 =>
    (if first then x else y end).f_bm21(7, 9)

  fun tuples(c: BM21C): U8 =>
    let one = Array[(BM21I1, U8)]
    push_tuple(one, (c, 77))
    try one(0)?._2 else 0 end

  fun push_tuple(a: Array[((BM21I1, U8) | (BM21I2, U8))], x: (BM21I2, U8)) =>
    a.push(x)

  fun tuple_aliases(c: BM21C): U8 =>
    let one = Array[BM21T1]
    push_tuple_alias(one, (c, 77))
    try one(0)?._2 else 0 end

  fun push_tuple_alias(a: Array[(BM21T1 | BM21T2)], x: BM21T2) =>
    a.push(x)

  fun found(find: (BM21Find1 | BM21Find2)): Bool =>
    find() isnt None

  fun found_reversed(find: (BM21Find2 | BM21Find1)): Bool =>
    find() isnt None

  fun literals(c: BM21C): U8 =>
    let a: (Array[{(BM21I2): U8} val] | Array[{(BM21I1): U8} val]) =
      [{(x) => x.f_bm21(7, 9) }]
    try a(0)?(c) else 0 end

  fun words[A: U8](a: A, u: U8, first: Bool): U32 =>
    let x = if first then a else u end
    let xs: (Array[U8] | Array[A]) = [a; u]
    try
      (x.u32() * 100) + (xs(0)?.u32() * 10) + xs(1)?.u32()
    else
      0
    end

  fun bools[B: Bool](a: B, b: Bool): Bool =>
    let xs = [a; b]
    try xs(0)? and not xs(1)? else false end

  fun bare(c: BM21C, first: Bool): U8 =>
    let a: @{(BM21I1): U8} = @{(x: BM21I1): U8 => x.f_bm21(7, 9) }
    let b: @{(BM21I2): U8} = @{(x: BM21I2): U8 => x.f_bm21(9, 7) }
    (if first then a else b end)(c)

  fun structs(): U8 =>
    let xs: (Array[BM21S[BM21I1]] | Array[BM21S[BM21I2]]) =
      [as BM21S[BM21I1]: BM21S[BM21I1](7); BM21S[BM21I2](9)]
    let ys: Array[BM21S[BM21I1]] = xs
    try (ys(0)?.v * 10) + ys(1)?.v else 0 end

  fun lambdas(b: U8): U8 =>
    // Do not rename `b`: the lambda captures `lambdas`'s `b`, not
    // BM21I2A.apply's first parameter `b` (ignored as `_`).
    let x: (BM21I2A | BM21I1A) = {(_, y) => b + y}
    x(1, 2)

  fun is_i1(x: (Array[BM21I1] | BM21Other)): Bool =>
    match \exhaustive\ x
    | let a: Array[BM21I1] => true
    | BM21Other => false
    end

  fun is_union(x: (Array[(BM21I2 | BM21I1)] | BM21Other)): Bool =>
    match \exhaustive\ x
    | let a: Array[(BM21I1 | BM21I2)] => true
    | BM21Other => false
    end

type BM22Fn is @{(U8): U8}

type BM22FnTag is BM22Fn tag

class BM22Main
  new create(runner: _Runner, idx: USize) =>
    let f: BM22Fn = @{(x: U8): U8 => x + 10 }
    let fv: BM22Fn val = f
    let fb: BM22Fn box = f
    let ft: BM22Fn tag = f
    let ft2: BM22FnTag = f
    let f2: BM22Fn = f
    let c: BM22Fn val = consume tag f2
    let r: BM22Fn val = recover tag f end
    let total = fv(1) + fb(2) + ft(3) + ft2(4) + c(5) + r(6)

    runner.done(idx, total == 81, "expected 81, got " + total.string())

class BM23Main
  new create(runner: _Runner, idx: USize) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let f': @{(): I32} = f
    let g: @{(): I32} = @{(): I32 => 2}
    var code: I32 = 0

    let lit = @{(): I32 => 3}
    let lit': @{(): I32} = lit
    if (f is f') and (f isnt g) and (lit is lit') and (lit isnt f) then
      code = code or 1
    end

    let t: (@{(): I32}, U8) = (f, 1)
    let u: (@{(): I32}, U8) = (f', 1)
    let v: (@{(): I32}, U8) = (g, 1)
    if (t is u) and (t isnt v) then code = code or 2 end

    let bt: ((@{(): I32}, U8) | None) = t
    let bu: ((@{(): I32}, U8) | None) = u
    let bv: ((@{(): I32}, U8) | None) = v
    if (bt is bu) and (bt isnt bv) and (bt is t) then code = code or 4 end

    let other = @{(): I32 => 4}
    let lt = (lit, U8(1))
    let ot = (other, U8(1))
    if (lt is (lit, U8(1))) and (lt isnt ot) then code = code or 8 end

    let blt: ((@{(): I32}, U8) | None) = lt
    let blt': ((@{(): I32}, U8) | None) = (lit', U8(1))
    if (blt is blt') and (blt' is blt) and (blt isnt bt) then
      code = code or 16
    end

    let nt: (Any val, U8) = (None, 1)
    let bnt: ((Any val, U8) | None) = nt
    if (bt isnt bnt) and (bnt isnt bt) then code = code or 32 end

    runner.done(idx, code == 63, "code=" + code.string() + " expected=63")

type _BM24Boxed is ((@{(): I32}, U8) | (Any val, U8))

class BM24Main
  new create(runner: _Runner, idx: USize) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let bf: _BM24Boxed = (f, U8(1))
    let with_tuple: (Any val, U8) = ((U8(1), U8(2)), 1)
    let with_number: (Any val, U8) = (U64(1), 1)
    let with_small_number: (Any val, U8) = (U32(1), 1)
    let with_object: (Any val, U8) = ("s", 1)
    var code: I32 = 0

    if (with_tuple isnt bf) and (bf isnt with_tuple) then code = code or 1 end
    if
      (with_number isnt bf) and (bf isnt with_number) and
        (with_small_number isnt bf) and (bf isnt with_small_number)
    then
      code = code or 2
    end
    if (with_object isnt bf) and (bf isnt with_object) then code = code or 4 end

    let boxed_tuple: _BM24Boxed = with_tuple
    if (boxed_tuple isnt bf) and (bf isnt boxed_tuple) then code = code or 8 end
    if with_tuple is boxed_tuple then code = code or 16 end

    runner.done(idx, code == 31, "code=" + code.string() + " expected=31")

type _BM25Boxed is ((@{(): I32}, U8) | ((U8, U8), U8) | None)

class BM25Main
  new create(runner: _Runner, idx: USize) =>
    let f: @{(): I32} = @{(): I32 => 1}
    let nested: ((U8, U8), U8) = ((1, 2), 1)
    let bf: _BM25Boxed = (f, U8(1))
    let bnested: _BM25Boxed = nested
    var code: I32 = 0

    if (nested isnt bf) and (bf isnt nested) then code = code or 1 end
    if (bnested isnt bf) and (bf isnt bnested) then code = code or 2 end
    if nested is bnested then code = code or 4 end

    runner.done(idx, code == 7, "code=" + code.string() + " expected=7")

trait BM26T[A: Any val]
  fun box f(x: U8 = 0): U8 => 0

  fun box f(x: U8 = 0): U8 iftype A <: U8 =>
    {(): U8 => var i: U8 = 0; while i < x do i = i + 1 end; i}()

  fun box g(): U8 =>
    try error else {(): U8 => let r: U8 = 4; r}() end

  fun box g(): U8 iftype A <: U16 =>
    object fun h(): U8 => let q: U8 = 9; q end.h()

class BM26Default is BM26T[String]
  fun box f(
    x: U8 = object
      let z: U8 = {(): U8 => 3}()
      fun h(): U8 => z
    end.h())
    : U8
  =>
    x

class BM26Loops is BM26T[String]
  fun box f(x: U8 = 0): U8 =>
    let o =
      object
        var n: U8 = 1
        fun ref go(): U8 =>
          for i in [as U8: 1; 2].values() do n = n + i end
          match n
          | let m: U8 if m > 3 => m
          else
            0
          end
      end
    let nested =
      {(k: U8): U8 =>
        {(): U8 =>
          let j = k
          try if j > 0 then error end; 0 else j end
        }()
      }
    o.go() + nested(x)

class BM26Specialized[B: Any val] is BM26T[B]
  fun box f(x: U8 = 0): U8 iftype B <: U8 =>
    {(): U8 => let t: U8 = 40; t + x}()

class BM26Bare is BM26T[U8]
  fun box f(x: U8 = 0): U8 =>
    (@{(y: U8): U8 => let z = y; z})(x)

class BM26Inherits is BM26T[U16]

class BM26Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print("default " + BM26Default.f().string())
    sink.print("loops " + BM26Loops.f(5).string())
    sink.print("specialized " + BM26Specialized[U8].f(2).string())
    sink.print("unguarded " + BM26Specialized[String].f(2).string())
    sink.print("bare " + BM26Bare.f(6).string())
    sink.print("inherits " + BM26Inherits.f(3).string())
    sink.print("g " + BM26Loops.g().string() + " " + BM26Inherits.g().string())
    let exp: String =
      "default 3\nloops 9\nspecialized 42\nunguarded 0\nbare 6\n" +
      "inherits 0\ng 4 9\n"
    sink.finish(exp, runner, idx)

interface val BM28Holder[X: Any val]
  fun get_bm28(): X

primitive BM28Id
  fun apply[X: Any val](x: X): X => x

class val BM28Name is Stringable
  let _name: String
  new val create(name: String) => _name = name
  fun string(): String iso^ => _name.clone()

primitive BM28Literals[A: Any val]
  fun run(a: A, b: A, out: OutStream) =>
    iftype A <: Stringable val then
      let results = Array[String]

      let bare: @{(A, A): A} = @{(x: A, y: A): A => y}
      results.push(bare(a, b).string())

      let bare_inferred: @{(A): A} = @{(x) => x}
      results.push(bare_inferred(a).string())

      let lambda: {(A, A): A} val = {(x: A, y: A): A => y} val
      results.push(lambda(a, b).string())

      let inferred: {(A): A} val = {(x) => x} val
      results.push(inferred(a).string())

      let array = {(x: A, y: A): Array[A] => [x; y]}
      for x in array(a, b).values() do
        results.push(x.string())
      end

      let tuple = {(p: (A, U8)): (U8, A) => (p._2, p._1)}
      (let n, let t) = tuple((a, 7))
      results.push(n.string() + t.string())

      let nested = {(x: A): A => let l = {(y: A): A => y}; l(x)}
      results.push(nested(a).string())

      let narrowed_again = {(x: A): String =>
        iftype A <: Stringable val then x.string() else "none" end
      }
      results.push(narrowed_again(a))

      let written_capture = {()(c: A = a, s: String = c.string())
        : (A, String)
      =>
        (c, s)
      }
      (let c, let s) = written_capture()
      results.push(c.string() + s)

      let inferred_capture = {()(c = a): String => c.string() + b.string()}
      results.push(inferred_capture())

      let holder: BM28Holder[A] =
        object val is BM28Holder[A]
          let _a: A = a
          fun get_bm28(): A => _a
        end
      results.push(holder.get_bm28().string())

      let partial = object val
        fun get_bm28(x: A): A => let l = BM28Id~apply[A](x); l()
      end
      results.push(partial.get_bm28(b).string())

      out.print(" ".join(results.values()))
    else
      out.print("not Stringable")
    end

class val BM28NotStringable

class BM28Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    BM28Literals[U8].run(1, 2, sink)
    BM28Literals[String].run("a", "b", sink)
    BM28Literals[BM28Name].run(BM28Name("n"), BM28Name("m"), sink)
    BM28Literals[(U8 | String)].run(3, "c", sink)
    BM28Literals[Bool].run(true, false, sink)
    BM28Literals[BM28NotStringable].run(BM28NotStringable, BM28NotStringable,
      sink)
    let exp: String =
      "2 1 2 1 1 2 71 1 1 11 12 1 2\nb a b a a b 7a a a aa ab a b\n" +
      "m n m n n m 7n n n nn nm n m\nc 3 c 3 3 c 73 3 3 33 3c 3 c\n" +
      "false true false true true false 7true true true truetrue truefalse " +
      "true false\nnot Stringable\n"
    sink.finish(exp, runner, idx)

class BM29Point
  let x: U32
  new create(x': U32) => x = x'
  fun @eq(that: BM29Point box): Bool => that.x == 1

class BM29IsoResult
  new iso create() => None
  fun @eq(that: BM29IsoResult box): Bool => true

class BM29TrnResult
  new trn create() => None
  fun @eq(that: BM29TrnResult box): Bool => true

primitive BM29TwoHundred
  fun @eq(that: U8): Bool => that == 200

primitive BM29IsTrue
  fun @eq(that: Bool): Bool => that

primitive BM29IsNone
  fun @eq(that: None): Bool => true

primitive BM29MinusFive
  fun @eq(that: I8): Bool => that == -5

primitive BM29MinusSeven
  fun @eq(that: I128): Bool => that == -7

primitive BM29OneAndAHalf
  fun @eq(that: F32): Bool => that == 1.5

primitive BM29ATuple
  fun @eq(that: (U8, Bool, U64)): Bool =>
    (that._1 == 200) and that._2 and (that._3 == 9)

struct BM29Three
  var n: U8 = 3
  fun @eq(that: BM29Three box): Bool => that.n == 3

actor BM29AnActor
  fun @eq(that: Any tag): Bool => true

class BM29Generic[A: Any #read]
  let a: A
  new create(a': A) => a = a'
  fun @eq(that: A): Bool => true

trait BM29MatchesThis
  fun @eq(that: U32): Bool
  fun ref run(x: U32): Bool => match x | this => true else false end

class BM29Wider is BM29MatchesThis
  fun @eq(that: (U32 | None)): Bool =>
    match that
    | let u: U32 => u == 9
    | None => false
    end

class BM29One is BM29MatchesThis
  fun @eq(that: U32): Bool => that == 1

class BM29Two is BM29MatchesThis
  fun @eq(that: U32): Bool => that == 2

interface BM29TakesU8
  fun @eq(that: U8): Bool

trait BM29TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool

class BM29Seven is BM29TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool =>
    match that
    | let u: U8 => u == 7
    | None => true
    end

class BM29Eight
  fun @eq(that: U8): Bool => that == 8

class BM29Nothing is BM29TakesU8OrNone
  fun @eq(that: (U8 | None)): Bool => false

primitive BM29Make
  fun apply(): (BM29TakesAny iso^ & BM29AlsoTakesAny iso^) => BM29Both

interface BM29TakesAny
  fun @eq(that: Any box): Bool

trait BM29AlsoTakesAny
  fun @eq(that: Any box): Bool

class BM29Both is BM29AlsoTakesAny
  new iso create() => None
  fun @eq(that: Any box): Bool => true

class BM29Main
  var _check: I32 = 0
  var _fail_at: I32 = 0

  new create(runner: _Runner, idx: USize) =>
    let one: BM29Point ref = BM29Point(1)
    check(true, match one | one => true else false end)
    check(false, match BM29Point(2) | one => true else false end)

    let result: BM29IsoResult ref = BM29IsoResult
    check(true, match result | BM29IsoResult => true else false end)

    let trn_result: BM29TrnResult ref = BM29TrnResult
    check(true, match trn_result | BM29TrnResult => true else false end)

    check(true, match U8(200) | BM29TwoHundred => true else false end)
    check(false, match U8(100) | BM29TwoHundred => true else false end)

    check(true, match true | BM29IsTrue => true else false end)
    check(false, match false | BM29IsTrue => true else false end)
    check(true, match one_or_none(false) | BM29IsNone => true else false end)
    check(false, match one_or_none(true) | BM29IsNone => true else false end)
    check(true, match I8(-5) | BM29MinusFive => true else false end)
    check(true, match I128(-7) | BM29MinusSeven => true else false end)
    check(false, match I128(7) | BM29MinusSeven => true else false end)
    check(true, match F32(1.5) | BM29OneAndAHalf => true else false end)
    check(true, match (U8(200), true, U64(9)) |
      BM29ATuple => true else false end)
    check(false, match (U8(200), true, U64(8)) |
      BM29ATuple => true else false end)
    let boxed: Any val = (U8(200), true, U64(9))
    check(true, match boxed | BM29ATuple => true else false end)

    let three: BM29Three ref = BM29Three
    check(true, match three | three => true else false end)

    let an_actor = BM29AnActor
    check(true, match "x" | an_actor => true else false end)

    let generic: BM29Generic[U32] ref = BM29Generic[U32](3)
    check(true, match U32(1) | generic => true else false end)

    let as_iso: BM29One iso = recover BM29One end
    check(true, match U32(1) | as_iso => true else false end)
    let as_tag: BM29One tag = BM29One
    check(true, match U32(1) | as_tag => true else false end)

    check(true, BM29One.run(1))
    check(false, BM29One.run(2))
    check(false, BM29Two.run(1))
    check(true, BM29Two.run(2))
    check(true, BM29Wider.run(9))
    check(false, BM29Wider.run(8))
    check(true, in_generic[BM29One](BM29One, 1))
    check(false, in_generic[BM29Two](BM29Two, 1))

    check(true, match (U32(1), U32(2)) |
      (BM29One, BM29Two) => true else false end)
    check(false, match (U32(1), U32(1)) |
      (BM29One, BM29Two) => true else false end)

    let as_interface: BM29TakesAny ref = BM29Both
    check(true, match one | as_interface => true else false end)

    let both: (BM29TakesAny ref & BM29AlsoTakesAny ref) = BM29Both
    check(true, match both | BM29Make() => true else false end)

    let seven: (BM29TakesU8 ref & BM29TakesU8OrNone ref) = BM29Seven
    let nothing: (BM29TakesU8OrNone ref & BM29TakesU8 ref) = BM29Nothing
    check(true, match U8(7) | seven => true else false end)
    check(false, match U8(8) | seven => true else false end)
    check(false, match U8(7) | nothing => true else false end)
    let none: (U8 | None | String) = None
    check(true, match none | seven => true else false end)

    let members: Array[(BM29Eight | (BM29TakesU8 & BM29TakesU8OrNone))] =
      [as (BM29Eight | (BM29TakesU8 & BM29TakesU8OrNone)): BM29Eight; BM29Seven]
    for (i, member) in members.pairs() do
      check(i == 0, match U8(8) | member => true else false end)
      check(i == 1, match U8(7) | member => true else false end)
    end

    runner.done(idx, _fail_at == 0, "failed check " + _fail_at.string())

  fun one_or_none(one: Bool): (U8 | None) =>
    if one then U8(1) else None end

  fun in_generic[A: BM29MatchesThis ref](a: A, x: U32): Bool =>
    match x | a => true else false end

  fun ref check(expected: Bool, actual: Bool) =>
    _check = _check + 1
    if (expected != actual) and (_fail_at == 0) then
      _fail_at = _check
    end

trait val BM30T
  fun val f(x: U8): U64
  fun @val_f(x: U8): U64
  fun val g(x: U8): String
  fun @val_g(x: U8): None

class val BM30C is BM30T
  fun val f(x: U8): U64 => 10 + x.u64()
  fun @val_f(x: U8): U64 => 20 + x.u64()
  fun val g(x: U8): String => "g of C"
  fun @val_g(x: U8): None => None

class val BM30D is BM30T
  fun val f(x: U8): U64 => 0
  fun @val_f(x: U8): U64 => 0
  fun val g(x: U8): String => "g of D"
  fun @val_g(x: U8): None => None

class BM30Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    show(sink, BM30C)
    show(sink, BM30D)
    let exp: String = "11\n22\ng of C\nNone\n0\n0\ng of D\nNone\n"
    sink.finish(exp, runner, idx)

  fun show(out: OutStream, t: BM30T) =>
    out.print(t.f(1).string())
    out.print(t.val_f(2).string())
    out.print(t.g(3))
    out.print(t.val_g(4).string())

class BM31Cell[A: Any #any*]
primitive BM31D[A: Any #any]
  fun @f(x: U8): U8 => x
  fun @f(x: U8 = 7): U8 iftype A <: BM31Cell[String iso] ref => x
class BM31Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    sink.print((BM31D[BM31Cell[String iso] ref]~f())().string())
    sink.print(BM31D[BM31Cell[String iso^] ref].f(1).string())
    let exp: String = "7\n1\n"
    sink.finish(exp, runner, idx)

trait _BM32T
  fun f(a: U32 = 1, b: U32 = 1, c: U32 = 1, d: U32 = 1): U32
  fun part(a: U32, b: U32 = 1): U32 ?
  fun wide(a: (U32 | None), b: (U32, U8) = (1, 1), c: U32 = 1): U32

class _BM32C is _BM32T
  new create() => None

  fun f(a: U32 = 5, b: U32 = 6, c: U32 = 7, d: U32 = 8): U32 =>
    (a * 1000) + (b * 100) + (c * 10) + d

  fun part(a: U32, b: U32 = 2): U32 ? =>
    if a == 0 then error end
    (a * 10) + b

  fun wide(a: (U32 | None), b: (U32, U8) = (2, 3), c: U32 = 4): U32 =>
    let a' = match a | let n: U32 => n | None => 9 end
    (a' * 1000) + (b._1 * 100) + (b._2.u32() * 10) + c

interface _BM32All
  fun box apply(a: U32 = 0, b: U32 = 0, c: U32 = 0, d: U32 = 0): U32

interface _BM32Last
  fun box apply(a: U32, b: U32, c: U32 = 0, d: U32 = 0): (U32 | None)

interface _BM32Boxed
  fun box apply(a: (U32 | None), b: (U32, U8) = (0, 0), c: U32 = 0)
    : (U32 | None)

interface val _BM32Make
  new val create(a: U32 = 1, b: U32 = 1)
  fun sum_bm32(): U32

class val _BM32Made is _BM32Make
  let _sum: U32
  new val create(a: U32 = 2, b: U32 = 3) => _sum = (a * 10) + b
  fun sum_bm32(): U32 => _sum

trait val _BM32Bare
  new val create()
  fun @g(a: U32, b: U32 = 1, c: U32 = 1): U32

primitive _BM32BareA is _BM32Bare
  fun @g(a: U32, b: U32 = 2, c: U32 = 3): U32 => (a * 100) + (b * 10) + c

primitive _BM32BareB is _BM32Bare
  fun @g(a: U32, b: U32 = 4, c: U32 = 5): U32 => (a * 100) + (b * 10) + c

primitive _BM32Spec
  fun @bare[A: Any val](a: U32, b: U32 = 1): U32 => (a * 10) + b
  fun @bare[A: Any val](a: U32, b: U32 = 2): U32 iftype A <: U8 => (a * 10) + b
  fun f[A: Any val](a: U32, b: U32 = 3): U32 => (a * 10) + b
  fun f[A: Any val](a: U32, b: U32 = 4): U32 iftype A <: U8 => (a * 10) + b

primitive _BM32Generic
  fun make[A: _BM32Make](): String =>
    let m = A~create()
    m().sum_bm32().string() + " " + m(5).sum_bm32().string() + " "
      + m(where b = 7).sum_bm32().string()

  fun bare[A: _BM32Bare](a: A): String =>
    let g = a~g()
    g(1).string() + " " + g(1 where c = 9).string()

  fun spec[A: Any val](): String =>
    let s = _BM32Spec~bare[A]()
    let f = _BM32Spec~f[A]()
    s(1).string() + " " + f(1).string()

  fun inside[A: _BM32Needs #read](x: A): String =>
    iftype A <: _BM32Omits #read then (x~needs_bm32())().string() else "" end

  fun narrowed[A: Any val](x: _BM32T): String =>
    iftype A <: U8 then (x~f())().string() else (x~f(0))().string() end

interface _BM32Needs
  fun needs_bm32(x: U8): U32

interface _BM32Omits
  fun needs_bm32(x: (U8 | None) = None): U32

class _BM32Both
  new create() => None
  fun needs_bm32(x: (U8 | None) = 9): U32 =>
    match x | let n: U8 => n.u32() else 0 end

interface tag _BM32Sends
  be send_bm32(out: OutStream, a: U32, b: U32 = 1)

actor _BM32Actor
  be send_bm32(out: OutStream, a: U32, b: U32 = 2) =>
    out.print("behavior " + a.string() + " " + b.string())

  be _sync(sink: _LineSink, exp: String, runner: _Runner, idx: USize) =>
    sink.finish(exp, runner, idx)

class _BM32Counter
  var n: U32 = 4

  fun ref next(a: U32, b: U32 = 1): U32 =>
    n = n + 1
    (n * 100) + (a * 10) + b

primitive _BM32Where
  fun line(x: U32, loc: SourceLoc = __loc, y: U32 = 8): String =>
    loc.line().string() + " " + y.string()

class BM32Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let out: OutStream = sink
    let t: _BM32T = _BM32C
    let l = t~f()
    out.print("direct " + l().string() + " " + l(0).string() + " "
      + l(where b = 0).string() + " " + l(where c = 0).string() + " "
      + l(where d = 0).string() + " " + l(0 where d = 0).string() + " "
      + l(where b = 0, d = 0).string() + " " + l(0, 0, 0).string())

    let bound = t~f(where b = 0)
    out.print("bound " + bound().string() + " " + bound(9).string() + " "
      + bound(where c = 9).string() + " " + bound(where d = 9).string())

    let all: _BM32All = l
    let last: _BM32Last = l
    out.print("interfaces " + all().string() + " " + all(0).string() + " "
      + all(where b = 0).string() + " " + all(0 where d = 0).string() + " "
      + last(0, 0).string() + " " + last(0, 0 where d = 0).string() + " "
      + last(1, 2, 3, 4).string())

    let n = l~apply()
    let nn = n~apply(0)
    out.print("nested " + n().string() + " " + n(where b = 0).string() + " "
      + nn().string() + " " + nn(where d = 0).string())

    let p = t~part()
    out.print("partial " + try p(3)?.string() else "error" end + " "
      + try p(0)?.string() else "error" end + " "
      + try p(3, 4)?.string() else "error" end)

    let w = t~wide()
    let boxed: _BM32Boxed = w
    out.print("wide " + w(1).string() + " " + w(None).string() + " "
      + w(1, (5, 6)).string() + " " + w(1 where c = 0).string() + " "
      + boxed(1).string() + " " + boxed(None, (5, 6)).string())

    out.print("constructor " + _BM32Generic.make[_BM32Made]())
    out.print("bare " + _BM32Generic.bare[_BM32BareA](_BM32BareA) + " "
      + _BM32Generic.bare[_BM32BareB](_BM32BareB))
    out.print("specialization " + _BM32Generic.spec[U8]() + " "
      + _BM32Generic.spec[U16]())
    out.print("iftype " + _BM32Generic.narrowed[U8](t) + " "
      + _BM32Generic.narrowed[U16](t) + " " +
        _BM32Generic.inside[_BM32Both](_BM32Both))

    let c: _BM32Counter = _BM32Counter
    let next = c~next()
    out.print("state " + next(0).string() + " " + next(0).string() + " "
      + c.n.string())

    let where' = _BM32Where~line(1)
    // Do not wrap or insert lines: call_line must match where'()'s line.
    let call_line = __loc.line() + 1
    out.print("location " + where'())

    let act = _BM32Actor
    let s: _BM32Sends = act
    (s~send_bm32(out))(1)
    let exp_before: String =
      "direct 5678 678 5078 5608 5670 670 5070 8\n" +
      "bound 5078 9078 5098 5079\ninterfaces 5678 678 5078 670 78 70 1234\n" +
      "nested 5678 5078 678 670\npartial 32 error 34\n" +
      "wide 1234 9234 1564 1230 1234 9564\nconstructor 23 53 27\n" +
      "bare 123 129 145 149\nspecialization 12 14 11 13\n" +
      "iftype 5678 678 9\nstate 501 601 6\n"
    let exp_after: String = "behavior 1 2\n"
    let exp: String =
      exp_before + "location " + call_line.string() + " 8\n" + exp_after
    act._sync(sink, exp, runner, idx)

class BM33C

class BM33G[A: #any*]

interface val BM33Give[A: #any*]
  fun give_bm33(): A
  fun extra_bm33(): U8

interface val BM33GivePlain
  fun give_bm33(): String iso
  fun extra_bm33(): U8

interface val BM33GiveEphemeral
  fun give_bm33(): String iso^

interface val BM33Take[A]
  fun take_bm33(a: A): U8
  fun extra_bm33(): U8

interface val BM33TakeIso
  fun take_bm33(a: String iso): U8

class val BM33Both
  fun extra_bm33(): U8 => 1
  fun take_bm33(a: String iso): U8 => a.size().u8()
  fun give_bm33(): String iso^ => recover String.>append("abc") end

interface val BM33Boxes[A, B: #any*]
  fun first_bm33(): BM33G[A] box
  fun second_bm33(): BM33G[B] box
  fun number_bm33(): U8

class val BM33TwoBoxes
  let a: BM33G[BM33C iso] = BM33G[BM33C iso]
  let b: BM33G[BM33C iso^] = BM33G[BM33C iso^]
  new val create() => None
  fun first_bm33(): BM33G[BM33C iso] box => a
  fun second_bm33(): BM33G[BM33C iso^] box => b
  fun number_bm33(): U8 => 5

interface val BM33HasNumber
  fun number_bm33(): U8

class val BM33Guarded[A: BM33C #send*]
  new val create() => None
  fun number_bm33(): String iftype A <: BM33C iso^ => "a"
  fun number_bm33(): U8 iftype A <: BM33C iso => 6
  fun number_bm33(): (U8 | String) => 7

type BM33Narrow is (BM33Take[String iso], BM33Give[String iso^], U32)
type BM33Wide is (BM33TakeIso, BM33GiveEphemeral, U32)
type BM33Mixed is (BM33Boxes[BM33C iso, BM33C iso^], U32)

primitive BM33Push[Wider: Any val]
  fun apply[X: Any val](a: Array[(X | Wider)], x: X) => a.push(x)

class BM33Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink
    let both: BM33Both val = BM33Both

    let a = Array[((BM33Give[String iso], U32) | (BM33GiveEphemeral, U32))]
    let b: Array[((BM33GivePlain, U32) | (BM33GiveEphemeral, U32))] = a
    let x: (BM33GivePlain, U32) = (both, 77)
    b.push(x)
    try
      match a(0)?
      | (_, let n: U32) => sink.print(n.string())
      end
    end

    let f =
      @{(x: ((BM33Give[String iso], U32) | (BM33GiveEphemeral, U32))): U32 =>
      match x | (_, let n: U32) => n end}
    let g: @{(((BM33GivePlain, U32) | (BM33GiveEphemeral, U32))): U32} = f
    sink.print(g(x).string())

    let wide = Array[BM33Wide]
    BM33Push[BM33Wide][BM33Narrow](wide, (both, both, 78))
    try sink.print(wide(0)?._3.string()) end
    try sink.print(wide(0)?._2.give_bm33().size().string()) end

    let mixed = Array[BM33Mixed]
    BM33Push[BM33Mixed][(BM33TwoBoxes, U32)](mixed, (BM33TwoBoxes, 79))
    try sink.print(mixed(0)?._2.string()) end
    try sink.print(mixed(0)?._1.number_bm33().string()) end

    let numbers = Array[(BM33HasNumber, U32)]
    BM33Push[(BM33HasNumber, U32)][(BM33Guarded[BM33C iso], U32)](numbers,
      (BM33Guarded[BM33C iso], 80))
    try sink.print(numbers(0)?._2.string()) end
    try sink.print(numbers(0)?._1.number_bm33().string()) end
    let exp: String = "77\n77\n78\n3\n79\n5\n80\n6\n"
    sink.finish(exp, runner, idx)

// match and as on tuples with a bare lambda. A bare lambda has no descriptor,
// so the descriptor of its tuple shows which type it has. Each check has its
// own class in the signatures, so that no check makes a tuple type reachable
// for another one.
class val BM34P[A]
  new val create() => None

type BM34Get[A] is @{(BM34P[A]): U32}
type BM34Add[A] is @{(BM34P[A], U8): U32}

class val BM34Two
class val BM34Nested
class val BM34Second
class val BM34Ignored
class val BM34Sizes
class val BM34Others
class val BM34Pointer
class val BM34As
class val BM34AsUnion
class val BM34One
class val BM34Eq
class val BM34Generic
class val BM34Args
class val BM34Whole
class val BM34Other
class val BM34Deep
class val BM34Inner
class val BM34Eph

interface val BM34Named
  fun name_bm34(): String

class val BM34Name
  fun name_bm34(): String => "name"

struct BM34Point
  var x: U32 = 5

primitive BM34IsSeven
  fun eq(f: BM34Get[BM34Eq]): Bool => f(BM34P[BM34Eq]) == 7

primitive BM34IsWhole
  fun eq(o: (BM34Get[BM34Whole], U8)): Bool => o._1(BM34P[BM34Whole]) == 7

// The tuple that it takes is stored in another way than those in the match.
primitive BM34IsOther
  fun eq(o: (BM34Get[BM34Other], (U8 | String))): Bool =>
    (o._1(BM34P[BM34Other]) == 7) and
      (match \exhaustive\ o._2
      | let n: U8 => n == 1
      | let s: String => s == "s"
      end)

primitive BM34IsDeep
  fun eq(o: (BM34Get[BM34Deep], U8)): Bool => o._1(BM34P[BM34Deep]) == 7

class val BM34Is
  let _n: U8
  new val create(n: U8) => _n = n
  fun eq(o: U8): Bool => _n == o

// They differ only in a ^, so one match can't tell them apart.
type BM34Shared is @{(BM34P[BM34Eph]): String iso}
type BM34Unique is @{(BM34P[BM34Eph]): String iso^}

trait BM34T1
  fun f_bm34(): ((@{(BM34Name): U32}, U8) | U16)
trait BM34T2
  fun f_bm34(): ((@{(BM34Point): U32}, U8) | U16)
class BM34Both is (BM34T1 & BM34T2)
  fun f_bm34(): U16 => 9

primitive BM34Pick[T: (Any val & Stringable val)]
  fun apply(
    x: ((@{(BM34P[BM34Generic], T): T}, U8) | (@{(BM34P[BM34Generic]): T}, U8)
      | None),
    v: T): String
  =>
    let p = BM34P[BM34Generic]
    match \exhaustive\ x
    | (let f: @{(BM34P[BM34Generic]): T}, _) => "none " + f(p).string()
    | (let f: @{(BM34P[BM34Generic], T): T}, _) => "one " + f(p, v).string()
    | None => "None"
    end

// Whether the case can match depends on the type argument.
primitive BM34IfU8[T: Any val]
  fun apply(x: (@{(BM34P[BM34Args], T): U32}, U8)): String =>
    match x
    | (let f: @{(BM34P[BM34Args], U8): U32}, _) =>
      "u8 " + f(BM34P[BM34Args], 3).string()
    else
      "else"
    end

  fun nested(x: ((@{(BM34P[BM34Args], T): U32}, U8), U8)): String =>
    match x
    | ((let f: @{(BM34P[BM34Args], U8): U32}, _), 1) =>
      "u8 " + f(BM34P[BM34Args], 4).string()
    else
      "else"
    end

class BM34Main
  new create(runner: _Runner, idx: USize) =>
    let sink = _LineSink

    sink.print(two((@{(p: BM34P[BM34Two]): U32 => 7}, 1)))
    sink.print(two((@{(p: BM34P[BM34Two], n: U8): U32 => n.u32() + 100}, 2)))

    sink.print(nested(((@{(p: BM34P[BM34Nested]): U32 => 7}, 3), "n")))
    sink.print(nested(((@{(p: BM34P[BM34Nested], n: U8): U32 => n.u32()}, 4),
      "n")))
    sink.print(nested(None))

    sink.print(second((1, @{(p: BM34P[BM34Second]): U32 => 7})))
    sink.print(second((1, @{(p: BM34P[BM34Second], n: U8): U32 => 8})))

    sink.print(ignored((@{(p: BM34P[BM34Ignored]): U32 => 7}, 1)))
    sink.print(ignored((@{(p: BM34P[BM34Ignored], n: U8): U32 => 8}, 2)))

    let sized: BM34Get[BM34Sizes] = @{(p: BM34P[BM34Sizes]): U32 => 7}
    let sized': BM34Add[BM34Sizes] =
      @{(p: BM34P[BM34Sizes], n: U8): U32 => 8}
    sink.print(sizes((sized, 1)))
    sink.print(sizes(("s", 2, sized)))
    sink.print(sizes(("s", 3, sized')))
    sink.print(sizes(None))

    sink.print(others((@{(p: BM34P[BM34Others]): U32 => 7}, 1)))
    sink.print(others(("text", 2)))
    sink.print(others((BM34Name, 3)))
    sink.print(others((BM34Point, 4)))
    sink.print(others(None))

    sink.print(pointer((@{(p: BM34P[BM34Pointer]): U32 => 7}, 1)))
    sink.print(pointer((Pointer[None], 2)))
    sink.print(pointer((USize(3), 3)))

    sink.print(cast((@{(p: BM34P[BM34As]): U32 => 7}, 1)))
    sink.print(cast((@{(p: BM34P[BM34As], n: U8): U32 => 8}, 1)))
    sink.print(cast_union((@{(p: BM34P[BM34AsUnion], n: U8): U32 => 8}, 1)))
    sink.print(cast_union("text"))

    sink.print(one((@{(p: BM34P[BM34One]): U32 => 7}, 9)))
    sink.print(one((@{(p: BM34P[BM34One]): U32 => 7}, 8)))

    sink.print(equal((@{(p: BM34P[BM34Eq]): U32 => 7}, 1)))
    sink.print(equal((@{(p: BM34P[BM34Eq]): U32 => 8}, 1)))
    sink.print(equal((@{(p: BM34P[BM34Eq], n: U8): U32 => 7}, 1)))

    sink.print(BM34Pick[U32](
      (@{(p: BM34P[BM34Generic], x: U32): U32 => x + 1}, 0), 41))
    sink.print(BM34Pick[U32]((@{(p: BM34P[BM34Generic]): U32 => 9}, 0), 41))
    sink.print(BM34Pick[U32](None, 41))

    let to_u8 = @{(p: BM34P[BM34Args], n: U8): U32 => n.u32()}
    let to_u16 = @{(p: BM34P[BM34Args], n: U16): U32 => n.u32()}
    sink.print(BM34IfU8[U8]((to_u8, 1)))
    sink.print(BM34IfU8[U16]((to_u16, 1)))
    sink.print(BM34IfU8[U8].nested(((to_u8, 1), 1)))
    sink.print(BM34IfU8[U16].nested(((to_u16, 1), 1)))

    sink.print(whole((@{(p: BM34P[BM34Whole]): U32 => 7}, 1)))
    sink.print(whole((@{(p: BM34P[BM34Whole]): U32 => 8}, 1)))
    sink.print(whole((@{(p: BM34P[BM34Whole], n: U8): U32 => 7}, 1)))
    sink.print(whole((BM34Name, 1)))

    sink.print(other((@{(p: BM34P[BM34Other]): U32 => 7}, 1)))
    sink.print(other((@{(p: BM34P[BM34Other]): U32 => 7}, "s")))
    sink.print(other((@{(p: BM34P[BM34Other], n: U8): U32 => 7}, 1)))

    sink.print(deep((1, (@{(p: BM34P[BM34Deep]): U32 => 7}, 1))))
    sink.print(deep((1, (@{(p: BM34P[BM34Deep], n: U8): U32 => 7}, 1))))
    sink.print(deep((1, (BM34Name, 1))))

    sink.print(inner((1, @{(p: BM34P[BM34Inner]): U32 => 7}), "a"))
    sink.print(inner((1, BM34Name), "a"))
    sink.print(inner((2, BM34Name), None))

    sink.print(shared((@{(p: BM34P[BM34Eph]): String iso => "a".clone()}, 1)))
    sink.print(shared(None))
    sink.print(unique((@{(p: BM34P[BM34Eph]): String iso^ => "b".clone()}, 2)))
    sink.print(unique(None))

    // No value is in both tuples, so the call returns a U16.
    let both: (BM34T1 & BM34T2) = BM34Both
    let number: U16 = both.f_bm34()
    sink.print(number.string())

    let exp: String =
      "get 7 1\nadd 102 2\n" +
      "get 7 n\nadd 4 n\nNone\n" +
      "get\nadd\n" +
      "get 1\nadd 2\n" +
      "two 7\nget 7\nadd 8\nNone\n" +
      "get 7\ntext\nname\n5\nNone\n" +
      "get 7\nnull true\nnumber 3\n" +
      "get 7\nerror\nadd\nerror\n" +
      "nine\n7 8\n" +
      "seven\nget\nadd\n" +
      "one 42\nnone 9\nNone\n" +
      "u8 3\nelse\nu8 4\nelse\n" +
      "whole\nelse\nelse\nelse\n" +
      "other\nother\nelse\n" +
      "deep\nelse\nelse\n" +
      "get 7\nis name\nname\n" +
      "shared 1\nNone\nunique b 2\nNone\n" +
      "9\n"
    sink.finish(exp, runner, idx)

  fun tag two(x: ((BM34Get[BM34Two], U8) | (BM34Add[BM34Two], U8))): String =>
    let p = BM34P[BM34Two]
    match \exhaustive\ x
    | (let f: BM34Get[BM34Two], let n: U8) =>
      "get " + f(p).string() + " " + n.string()
    | (let f: BM34Add[BM34Two], let n: U8) =>
      "add " + f(p, n).string() + " " + n.string()
    end

  fun tag nested(
    x: (((BM34Get[BM34Nested], U8), String)
      | ((BM34Add[BM34Nested], U8), String) | None))
    : String
  =>
    let p = BM34P[BM34Nested]
    match \exhaustive\ x
    | ((let f: BM34Add[BM34Nested], let n: U8), let s: String) =>
      "add " + f(p, n).string() + " " + s
    | ((let f: BM34Get[BM34Nested], _), let s: String) =>
      "get " + f(p).string() + " " + s
    | None => "None"
    end

  fun tag second(x: ((U8, BM34Get[BM34Second]) | (U8, BM34Add[BM34Second])))
    : String
  =>
    match \exhaustive\ x
    | (_, let f: BM34Add[BM34Second]) => "add"
    | (_, let f: BM34Get[BM34Second]) => "get"
    end

  fun tag ignored(
    x: ((BM34Get[BM34Ignored], U8) | (BM34Add[BM34Ignored], U8)))
    : String
  =>
    match \exhaustive\ x
    | (let _: BM34Add[BM34Ignored], let n: U8) => "add " + n.string()
    | (let _: BM34Get[BM34Ignored], let n: U8) => "get " + n.string()
    end

  fun tag sizes(
    x: ((BM34Get[BM34Sizes], U8) | (String, U8, BM34Get[BM34Sizes])
      | (String, U8, BM34Add[BM34Sizes]) | None))
    : String
  =>
    let p = BM34P[BM34Sizes]
    match \exhaustive\ x
    | (let f: BM34Get[BM34Sizes], _) => "two " + f(p).string()
    | (_, _, let f: BM34Add[BM34Sizes]) => "add " + f(p, 1).string()
    | (_, _, let f: BM34Get[BM34Sizes]) => "get " + f(p).string()
    | None => "None"
    end

  fun tag others(
    x: ((BM34Get[BM34Others], U8) | (String, U8) | (BM34Named, U8)
      | (BM34Point, U8) | None))
    : String
  =>
    match \exhaustive\ x
    | (let s: String, _) => s
    | (let n: BM34Named, _) => n.name_bm34()
    | (let p: BM34Point, _) => p.x.string()
    | (let f: BM34Get[BM34Others], _) =>
      "get " + f(BM34P[BM34Others]).string()
    | None => "None"
    end

  fun tag pointer(
    x: ((Pointer[None] tag, U8) | (BM34Get[BM34Pointer], U8) | (USize, U8)))
    : String
  =>
    match \exhaustive\ x
    | (let f: BM34Get[BM34Pointer], _) =>
      "get " + f(BM34P[BM34Pointer]).string()
    | (let p: Pointer[None] tag, _) => "null " + p.is_null().string()
    | (let n: USize, _) => "number " + n.string()
    end

  fun tag cast(x: ((BM34Get[BM34As], U8) | (BM34Add[BM34As], U8))): String =>
    try
      "get " + (x as (BM34Get[BM34As], U8))._1(BM34P[BM34As]).string()
    else
      "error"
    end

  fun tag cast_union(
    x: ((BM34Get[BM34AsUnion], U8) | (BM34Add[BM34AsUnion], U8) | String))
    : String
  =>
    try
      match \exhaustive\
        x as ((BM34Get[BM34AsUnion], U8) | (BM34Add[BM34AsUnion], U8))
      | (let f: BM34Get[BM34AsUnion], _) => "get"
      | (let f: BM34Add[BM34AsUnion], _) => "add"
      end
    else
      "error"
    end

  fun tag one(x: (BM34Get[BM34One], U8)): String =>
    match \exhaustive\ x
    | (_, 9) => "nine"
    | (let f: BM34Get[BM34One], let n: U8) =>
      f(BM34P[BM34One]).string() + " " + n.string()
    end

  fun tag equal(x: ((BM34Get[BM34Eq], U8) | (BM34Add[BM34Eq], U8))): String =>
    match \exhaustive\ x
    | (BM34IsSeven, _) => "seven"
    | (let f: BM34Get[BM34Eq], _) => "get"
    | (let f: BM34Add[BM34Eq], _) => "add"
    end

  fun tag whole(
    x: ((BM34Get[BM34Whole], U8) | (BM34Add[BM34Whole], U8) | (BM34Named, U8)))
    : String
  =>
    match x | BM34IsWhole => "whole" else "else" end

  fun tag other(
    x: ((BM34Get[BM34Other], U8) | (BM34Get[BM34Other], String)
      | (BM34Add[BM34Other], U8)))
    : String
  =>
    match x | BM34IsOther => "other" else "else" end

  fun tag deep(
    x: ((U8, (BM34Get[BM34Deep], U8)) | (U8, (BM34Add[BM34Deep], U8))
      | (U8, (BM34Named, U8))))
    : String
  =>
    match x | (_, BM34IsDeep) => "deep" else "else" end

  // The match inside the first pattern has no bare type, and the element after
  // it can be a bare lambda.
  fun tag inner(
    x: ((U8, BM34Get[BM34Inner]) | (U8, BM34Named)),
    y: (String | None))
    : String
  =>
    match \exhaustive\ x
    | (BM34Is(match y | let s: String => 1 | None => 5 end),
      let n: BM34Named) => "is " + n.name_bm34()
    | (_, let n: BM34Named) => n.name_bm34()
    | (_, let f: BM34Get[BM34Inner]) =>
      "get " + f(BM34P[BM34Inner]).string()
    end

  fun tag shared(x: ((BM34Shared, U8) | None)): String =>
    match \exhaustive\ x
    | (let f: BM34Shared, let n: U8) => "shared " + n.string()
    | None => "None"
    end

  fun tag unique(x: ((BM34Unique, U8) | None)): String =>
    match \exhaustive\ x
    | (let f: BM34Unique, let n: U8) =>
      "unique " + f(BM34P[BM34Eph]) + " " + n.string()
    | None => "None"
    end

// The bare lambda in a tuple shows the capability of the object beside it. The
// collector follows the ref, iso and val objects, and not the tag ones, and a
// match can take them out as what they are.
type BM35Get is @{(BM35Held): U32}
type BM35Add is @{(BM35Held, U8): U32}
type BM35Local is ((BM35Get, BM35Held tag) | (BM35Add, BM35Held ref))
type BM35Sent is
  ( (BM35Get, BM35Held tag) | (BM35Add, BM35Held iso)
  | ((BM35Get, U8), BM35Held val) )

class BM35Name
  let _name: String
  new create(name: String) => _name = name
  fun apply(): String => _name

class BM35Held
  let _name: BM35Name
  new create(name': String) => _name = BM35Name(name')
  fun name(): String => _name()

primitive BM35Junk
  // New objects can take the memory of one that was freed too early.
  fun apply() =>
    let junk = Array[BM35Held]
    while junk.size() < 1000 do junk.push(BM35Held("junk")) end

// Gets objects that another actor made.
actor BM35Receiver
  let _main: BM35Main
  let _values: Array[BM35Sent] = _values.create()

  new create(main: BM35Main) => _main = main
  be take(x: BM35Sent) => _values.push(consume x)

  be collect(n: USize) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then collect(n - 1) else check() end

  fun ref check() =>
    var isos: USize = 0
    var vals: USize = 0
    var tags: USize = 0
    BM35Junk()

    while _values.size() > 0 do
      try
        match \exhaustive\ _values.pop()?
        | (let f: BM35Add, let held: BM35Held iso) =>
          if held.name() == "iso" then isos = isos + 1 end
        | ((let f: BM35Get, _), let held: BM35Held val) =>
          if held.name() == "val" then vals = vals + 1 end
        | (let f: BM35Get, _) => tags = tags + 1
        end
      end
    end
    _main.received(isos, vals, tags)

actor BM35Main
  let _runner: _Runner
  let _slot: USize
  let _locals: Array[BM35Local] = _locals.create()
  var _result: String = ""

  new create(runner: _Runner, idx: USize) =>
    _runner = runner
    _slot = idx
    let get: BM35Get = @{(h: BM35Held): U32 => 7}
    let add: BM35Add = @{(h: BM35Held, n: U8): U32 => 8}
    let receiver = BM35Receiver(this)
    var i: USize = 0

    while i < 50 do
      _locals.push((add, BM35Held("ref " + i.string())))
      _locals.push((get, BM35Held("tag")))
      receiver.take((add, recover BM35Held("iso") end))
      receiver.take(((get, 1), recover BM35Held("val") end))
      receiver.take((get, BM35Held("tag")))
      i = i + 1
    end
    collect(3, receiver)

  be collect(n: USize, receiver: BM35Receiver) =>
    @pony_triggergc(@pony_ctx())
    if n > 0 then
      collect(n - 1, receiver)
    else
      check()
      receiver.collect(3)
    end

  fun ref check() =>
    var refs: USize = 0
    BM35Junk()

    for x in _locals.values() do
      match x
      | (let f: BM35Add, let held: BM35Held ref) =>
        if held.name() == ("ref " + refs.string()) then refs = refs + 1 end
      end
    end
    _result = refs.string() + " ref"

  be received(isos: USize, vals: USize, tags: USize) =>
    let result: String = _result + ", " + isos.string() + " iso, " +
      vals.string() + " val, " + tags.string() + " tag"
    _runner.done(_slot, result == "50 ref, 50 iso, 50 val, 50 tag", result)

class val BM36C
  let n: U32 = 7

// `BM36C box` and `(BM36C val | BM36C box)` are subtypes of each other, but not
// statically equivalent. So these are two different types.
type BM36Box is @{(BM36C box): U32}
type BM36Union is @{((BM36C val | BM36C box)): U32}
type BM36BoxResult is @{(): BM36C box}
type BM36UnionResult is @{(): (BM36C val | BM36C box)}

primitive BM36P
  fun @boxed(x: BM36C box): U32 => x.n
  fun @unioned(x: (BM36C val | BM36C box)): U32 => x.n + 1

actor BM36Main
  new create(runner: _Runner, idx: USize) =>
    let box': BM36Box = @{(x: BM36C box): U32 => x.n}
    let union: BM36Union = @{(x: (BM36C val | BM36C box)): U32 => x.n + 1}
    let result: String = which((box', 1)) + ", " + which((union, 2)) + ", " +
      which((union, "")) + ", " + which((BM36P~boxed(), 1)) + ", " +
      which((BM36P~unioned(), 2)) + ", " +
      by_result((@{(): BM36C box => BM36C}, 1)) + ", " +
      by_result((@{(): (BM36C val | BM36C box) => BM36C}, 1)) + ", " +
      generic[BM36C]((union, 1)) + ", " + generic[BM36C]((box', 1))
    runner.done(idx,
      result == ("box 7, union 8, other 8, box 7, union 8, box, union, " +
        "generic 8, box 7"), result)

  fun by_result(x: ((BM36BoxResult, U8) | (BM36UnionResult, U8))): String =>
    match \exhaustive\ x
    | (let _: BM36BoxResult, _) => "box"
    | (let _: BM36UnionResult, _) => "union"
    end

  fun generic[A: BM36C #read](x: ((BM36Box, U8) | (BM36Union, U8))): String =>
    match x
    | (let f: @{((A | BM36C box)): U32}, _) => "generic " + f(BM36C).string()
    | (let f: BM36Box, _) => "box " + f(BM36C).string()
    else
      "neither"
    end

  fun which(
    x: ((BM36Box, U8) | (BM36Union, U8) | (BM36Union, String)))
    : String
  =>
    match \exhaustive\ x
    | (let f: BM36Box, _) => "box " + f(BM36C).string()
    | (let f: BM36Union, let n: U8) => "union " + f(BM36C).string()
    | (let f: BM36Union, _) => "other " + f(BM36C).string()
    end
