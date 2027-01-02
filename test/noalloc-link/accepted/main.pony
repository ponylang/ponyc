use @snprintf[I32](str: Pointer[U8] tag, size: USize, fmt: Pointer[U8] tag,
  ...)

use "cross_thin"
use "nested"
use "nested_import"
use "nested_op"
use "other"
use "passed"

struct Slot
  var p: Pointer[U8] tag = Pointer[U8]

class Pair
  let a: U64
  let b: U64

  new create(a': U64, b': U64) =>
    a = a'
    b = b'

  fun sum(): U64 =>
    a + b

class Accumulator
  var total: U64

  new \noalloc\ create(start: U64) =>
    total = start

  fun \noalloc\ ref add(x: U64) =>
    total = total + x

trait Notified
  fun \noalloc\ notify()

// A behaviour can implement a \noalloc\ function, and a call through the trait
// from a method that isn't \noalloc\ links.
actor Worker is Notified
  be \noalloc\ notify() =>
    None

  be run() =>
    _notify(this)

  fun _notify(n: Notified box) =>
    n.notify()

trait tag Sink
  be \noalloc\ put(s: String val)

// Sink's and Receiver's parameter types trace differently, so a call through
// Sink reaches a forwarding wrapper for Receiver's put.
actor Receiver is Sink
  be \noalloc\ put(s: String tag) =>
    None

primitive NestedStart
  fun \noalloc\ apply(j: NestedJob, n: U64): U64 => _start(j, n)

  fun _start(j: NestedJob, n: U64): U64 => j.job(n)

primitive CrossMainCaller
  fun \noalloc\ apply(n: U64): U64 => NestedStart(CrossOpJob, n)

primitive SamePkgDetJob is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp1, CrossThinBox(b.n + 7))

primitive SamePkgTwoHopJob is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    _fwd(op, b)

  fun _fwd(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(op, b)

trait val LocalUnvVT
  fun run(n: U64): U64

primitive LocalUnvVT1 is LocalUnvVT
  fun run(n: U64): U64 =>
    CrossNoInlineCallee.take_tuple((CrossThinBox(n), 2))

primitive LocalUnvVT2 is LocalUnvVT
  fun run(n: U64): U64 => n + 2

primitive LocalUnvVT3 is LocalUnvVT
  fun run(n: U64): U64 => n + 3

primitive LocalUnvVT4 is LocalUnvVT
  fun run(n: U64): U64 => n + 4

primitive LocalUnvVT5 is LocalUnvVT
  fun run(n: U64): U64 => n + 5

trait val LocalNoInlineOuter
  fun job(b: CrossThinBox box): U64

primitive LocalNoInlineOuter1 is LocalNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive LocalNoInlineOuter2 is LocalNoInlineOuter
  fun job(b: CrossThinBox box): U64 => b.n + 2

primitive LocalNoInlineOuter3 is LocalNoInlineOuter
  fun job(b: CrossThinBox box): U64 => b.n + 3

primitive LocalNoInlineOuter4 is LocalNoInlineOuter
  fun job(b: CrossThinBox box): U64 => b.n + 4

primitive LocalNoInlineOuter5 is LocalNoInlineOuter
  fun job(b: CrossThinBox box): U64 => CrossThinBox(b.n + 5).n

primitive LocalNoInlineOuterStart
  fun \noalloc\ apply(o: LocalNoInlineOuter, b: CrossThinBox box): U64 =>
    _start(o, b)

  fun _start(o: LocalNoInlineOuter, b: CrossThinBox box): U64 =>
    o.job(b)

trait val LocalCycNoInline
  fun job(b: CrossThinBox ref): U64

primitive LocalCycNoInline1 is LocalCycNoInline
  fun \noinline\ job(b: CrossThinBox ref): U64 =>
    if b.n > 1 then
      b.n = b.n / 2
      LocalCycNoInlineStart(LocalCycNoInline1, b)
    else
      CrossDetStart(CrossDetJob1, b)
    end

primitive LocalCycNoInline2 is LocalCycNoInline
  fun job(b: CrossThinBox ref): U64 => b.n + 2

primitive LocalCycNoInline3 is LocalCycNoInline
  fun job(b: CrossThinBox ref): U64 => b.n + 3

primitive LocalCycNoInline4 is LocalCycNoInline
  fun job(b: CrossThinBox ref): U64 => b.n + 4

primitive LocalCycNoInline5 is LocalCycNoInline
  fun job(b: CrossThinBox ref): U64 => CrossThinBox(b.n + 5).n

primitive LocalCycNoInlineStart
  fun \noalloc\ apply(j: LocalCycNoInline, b: CrossThinBox ref): U64 =>
    _start(j, b)

  fun _start(j: LocalCycNoInline, b: CrossThinBox ref): U64 =>
    j.job(b)

trait val LocalMixCallerVT
  fun call_it(j: CrossDetJob, b: CrossThinBox box): U64

primitive LocalMixCallerVT1 is LocalMixCallerVT
  fun \noinline\ call_it(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp1, CrossThinBox(1)) + _mid(CrossMixOuter1, j, b) +
      CrossTwoStepNIStart(CrossTwoStepNI1, CrossDetOp1, b)

  fun _mid(o: CrossMixOuter, j: CrossDetJob, b: CrossThinBox box): U64 =>
    o.job(j, b)

primitive LocalMixCallerVT2 is LocalMixCallerVT
  fun call_it(j: CrossDetJob, b: CrossThinBox box): U64 => b.n + 2

primitive LocalMixCallerVT3 is LocalMixCallerVT
  fun call_it(j: CrossDetJob, b: CrossThinBox box): U64 => b.n + 3

primitive LocalMixCallerVT4 is LocalMixCallerVT
  fun call_it(j: CrossDetJob, b: CrossThinBox box): U64 => b.n + 4

primitive LocalMixCallerVT5 is LocalMixCallerVT
  fun call_it(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossThinBox(b.n + 5).n

primitive CrossThinCalls
  fun \noalloc\ noalloc_trait(n: U64): U64 =>
    _call_noalloc_trait(CrossNoAllocOp1, n)

  fun _call_noalloc_trait(op: CrossNoAllocOp, n: U64): U64 =>
    op.run(CrossThinBox(n))

  fun \noalloc\ mixed_trait(n: U64): U64 =>
    _call_mixed_trait(CrossMixedNoAlloc, n)

  fun _call_mixed_trait(op: CrossMixedOp, n: U64): U64 =>
    op.run(CrossThinBox(n))

  fun \noalloc\ det_import(n: U64): U64 =>
    _det_mid(CrossDetJob1, n)

  fun \noalloc\ det_samepkg(n: U64): U64 =>
    _det_mid(SamePkgDetJob, n)

  fun \noalloc\ det_noinline(n: U64): U64 =>
    _det_mid(CrossDetNoInlineJob, n)

  // Unchecked helper so pony_opt_module holds the \noalloc\ call.
  fun _det_mid(j: CrossDetJob, n: U64): U64 =>
    CrossDetStart(j, CrossThinBox(n))

  fun \noalloc\ two_hop_import(n: U64): U64 =>
    _two_hop_mid(CrossTwoHopJob1, CrossDetOp1, n)

  fun \noalloc\ two_hop_samepkg(n: U64): U64 =>
    _two_hop_mid(SamePkgTwoHopJob, CrossDetOp1, n)

  fun _two_hop_mid(j: CrossTwoHopJob, op: CrossDetOp, n: U64): U64 =>
    CrossTwoHopStart(j, op, CrossThinBox(n))

  fun \noalloc\ bare_virtual(n: U64): U64 =>
    _bare_mid(CrossBareOp1, n)

  fun \noalloc\ bare_noinline(n: U64): U64 =>
    _bare_mid(CrossBareNoInline, n) +
      CrossBareUtil.take_tuple((CrossThinBox(n), 3))

  fun _bare_mid(op: CrossBareOp, n: U64): U64 =>
    op.run(CrossThinBox(n))

  fun \noalloc\ noinline_tuple(n: U64): U64 =>
    CrossNoInlineCallee.take_tuple((CrossThinBox(n), 3))

  fun \noalloc\ noinline_scalar(n: U64): U64 =>
    CrossNoInlineCallee.take_scalar(CrossThinBox(n), 4)

  fun \noalloc\ noinline_two_hop(n: U64): U64 =>
    CrossNoInlineCallee.take_two_hop((CrossThinBox(n), 5))

  fun \noalloc\ noinline_virtual(n: U64): U64 =>
    _noinline_virtual_mid(CrossNoInlineImpl1, n)

  fun _noinline_virtual_mid(op: CrossNoInlineTrait, n: U64): U64 =>
    op.run(CrossThinBox(n))

  fun \noalloc\ local_unv_vt(v: LocalUnvVT, n: U64): U64 =>
    _local_unv_mid(v, n)

  fun _local_unv_mid(v: LocalUnvVT, n: U64): U64 =>
    v.run(n)

  fun \noalloc\ noinline_vt_det(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuter1, n)

  fun \noalloc\ noinline_vt_det_noinline(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterDetNI, n)

  fun \noalloc\ noinline_vt_helper(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterHelper, n)

  fun \noalloc\ noinline_vt_rec_helper(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterRecHelper, n)

  fun \noalloc\ noinline_vt_two_hop(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterTwoHop, n)

  fun \noalloc\ noinline_vt_mix_tr(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterMixTR, n)

  fun \noalloc\ noinline_vt_mid_trait(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterMidTrait, n)

  fun \noalloc\ noinline_vt_all_na1(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterAllNA1, n)

  fun \noalloc\ noinline_vt_all_na2(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterAllNA2, n)

  fun \noalloc\ noinline_vt_mix_clean(n: U64): U64 =>
    _noinline_outer_mid(CrossNoInlineOuterMixClean, n)

  fun _noinline_outer_mid(o: CrossNoInlineOuter, n: U64): U64 =>
    o.job(CrossThinBox(n))

  fun \noalloc\ noinline_vt_tuple(n: U64): U64 =>
    _noinline_tuple_mid(CrossNoInlineTuple1, n)

  fun _noinline_tuple_mid(o: CrossNoInlineTuple, n: U64): U64 =>
    o.job((CrossThinBox(n), 3))

  fun \noalloc\ noinline_noalloc_mid(n: U64): U64 =>
    CrossNoInlineMidCallee.job(CrossThinBox(n))

  fun \noalloc\ noinline_noalloc_trait_mid(n: U64): U64 =>
    _noinline_mid_trait(CrossNoInlineMidTrait1, n)

  fun _noinline_mid_trait(o: CrossNoInlineMidTrait, n: U64): U64 =>
    o.job(CrossThinBox(n))

  fun \noalloc\ same_pkg_noinline_vt(n: U64): U64 =>
    _same_pkg_outer_mid(LocalNoInlineOuter1, n)

  fun _same_pkg_outer_mid(o: LocalNoInlineOuter, n: U64): U64 =>
    LocalNoInlineOuterStart(o, CrossThinBox(n))

  fun \noalloc\ same_pkg_noinline_cyc(n: U64): U64 =>
    _same_pkg_cyc_mid(LocalCycNoInline1, n)

  fun _same_pkg_cyc_mid(j: LocalCycNoInline, n: U64): U64 =>
    LocalCycNoInlineStart(j, CrossThinBox(n))

  fun \noalloc\ mix_outer_clean(
    l: LocalMixCallerVT,
    j: CrossDetJob,
    b: CrossThinBox box)
    : U64
  =>
    _mix_clean_mid(l, j, b)

  fun _mix_clean_mid(
    l: LocalMixCallerVT,
    j: CrossDetJob,
    b: CrossThinBox box)
    : U64
  =>
    l.call_it(j, b)

  fun \noalloc\ mix_outer_alloc(n: U64): U64 =>
    _mix_alloc_mid(CrossMixOuter2, CrossDetJob1, n)

  fun _mix_alloc_mid(o: CrossMixOuter, j: CrossDetJob, n: U64): U64 =>
    o.job(j, CrossThinBox(n))

  fun \noalloc\ exposed_peek(op: CrossPeekOp, b: CrossThinBox box): U64 =>
    CrossPeek(CrossThinBox(b.n), op, b)

  fun \noalloc\ exposed_peek_tuple(
    op: CrossPeekOp,
    b: CrossThinBox box)
    : U64
  =>
    CrossPeekTuple((CrossThinBox(b.n), 3), op, b)

  fun \noalloc\ exposed_peek_two_hop(
    op: CrossPeekOp,
    b: CrossThinBox box)
    : U64
  =>
    CrossPeekOuter(CrossThinBox(b.n), op, b)

// With this many implementers, a call through the trait goes through the
// vtable.
trait val Shape
  fun \noalloc\ area(scale: U64): U64

  fun \noalloc\ eq(that: Shape box): Bool =>
    area(1) == that.area(1)

  fun \noalloc\ checked(scale: U64): U64 ? =>
    if scale == 0 then error end
    area(scale)

  fun \noalloc\ moved(by: U64 = U64(5) + 1): U64 => by

class val Triangle is Shape
  fun \noalloc\ area(scale: U64): U64 => 1 * scale

  fun \noalloc\ moved(by: U64 = U64(7)): U64 => by

class val Square is Shape
  fun \noalloc\ area(scale: U64): U64 => 2 * scale

class val Circle is Shape
  fun \noalloc\ area(scale: U64): U64 => 3 * scale

class val Sized is Shape
  let _size: U64

  new val create(size: U64) =>
    _size = size

  fun \noalloc\ area(scale: U64): U64 => _size * scale

  // A call through Shape reaches a wrapper, because this isn't partial.
  fun \noalloc\ checked(scale: U64): U64 => 99

primitive Unit is Shape
  fun \noalloc\ area(scale: U64): U64 => 5 * scale

// This isn't a Shape. A call through Shape can't run its method, which
// allocates.
class Plot
  fun area(scale: U64): U64 =>
    Array[U8].init(0, scale.usize()).size().u64()

trait val Named
  fun \noalloc\ name(): U64 => 6

class val Star is (Shape & Named)
  fun \noalloc\ area(scale: U64): U64 => 6 * scale

class val Moon is (Shape & Named)
  fun \noalloc\ area(scale: U64): U64 => 7 * scale

class val Sun is (Shape & Named)
  fun \noalloc\ area(scale: U64): U64 => 8 * scale

class val Cloud is (Shape & Named)
  fun \noalloc\ area(scale: U64): U64 => 9 * scale

class val Rain is (Shape & Named)
  fun \noalloc\ area(scale: U64): U64 => 10 * scale

type AnyShape is (Triangle | Square | Circle | Sized | Unit)

primitive Shapes
  fun \noalloc\ area(s: Shape): U64 =>
    s.area(2)

  fun \noalloc\ in_union(s: (AnyShape | Star)): U64 =>
    s.area(3)

  fun \noalloc\ in_intersection(s: (Shape & Named)): U64 =>
    s.area(1) + s.name()

  fun \noalloc\ checked(s: Shape): U64 =>
    try s.checked(0)? else 7 end

  fun \noalloc\ chained(s: Shape): U64 =>
    s.>area(1).area(7)

  fun \noalloc\ moved(s: Shape): U64 =>
    s.moved() + _moved(s)

  // This isn't \noalloc\, and the method above calls it.
  fun _moved(s: Shape): U64 =>
    s.moved()

  fun \noalloc\ matches(s: Shape, pattern: Shape): Bool =>
    match s
    | pattern => true
    else
      false
    end

// The calls on Checked and Paired go through the vtable because each has more
// types than ponyc calls directly.
trait val Checked
  fun \noalloc\ check(x: U64): U64 ?

class val Unchecked is Checked
  fun \noalloc\ check(x: U64): U64 => x + 1

class val Unchecked2 is Checked
  fun \noalloc\ check(x: U64): U64 => x + 2

class val Unchecked3 is Checked
  fun \noalloc\ check(x: U64): U64 => x + 3

class val Unchecked4 is Checked
  fun \noalloc\ check(x: U64): U64 => x + 4

class val Unchecked5 is Checked
  fun \noalloc\ check(x: U64): U64 => x + 5

trait val Bare
  fun \noalloc\ @bare(x: U64): U64

primitive Bare1 is Bare
  fun \noalloc\ @bare(x: U64): U64 => x + 10

primitive Bare2 is Bare
  fun \noalloc\ @bare(x: U64): U64 => x + 20

trait val Paired
  fun \noalloc\ pair(p: (U64, U64)): U64

class val First is Paired
  fun \noalloc\ pair(p: (U64, U64)): U64 => p._1

class val Second is Paired
  fun \noalloc\ pair(p: (U64, U64)): U64 => p._2

class val Third is Paired
  fun \noalloc\ pair(p: (U64, U64)): U64 => p._1 + p._2

class val Fourth is Paired
  fun \noalloc\ pair(p: (U64, U64)): U64 => p._1 * p._2

class val Fifth is Paired
  fun \noalloc\ pair(p: (U64, U64)): U64 => p._1 xor p._2

// Nothing implements this.
trait val Unused
  fun \noalloc\ unused(): U64

primitive Few
  fun \noalloc\ check(c: Checked, x: U64): U64 =>
    try c.check(x)? else 0 end

  fun \noalloc\ bare(b: Bare, x: U64): U64 =>
    b.bare(x)

  fun \noalloc\ pair(p: Paired, x: U64): U64 =>
    p.pair((x, x + 1))

  fun \noalloc\ unused(u: (Unused | None)): U64 =>
    match u
    | let u': Unused => u'.unused()
    else
      3
    end

primitive Steps
  // LTO finds out that this runs Step1's method.
  fun \noalloc\ first(n: U64): U64 =>
    let s: Step = Step1
    s.step(n)

  fun \noalloc\ any(s: Step, n: U64): U64 =>
    s.step(n)

  // Makes ThinLTO import Step1's method.
  fun direct(n: U64): U64 =>
    Step1.step(n)

primitive Opaque
  fun \noalloc\ apply(n: U64): U64 =>
    DoNotOptimise[U64](n)
    DoNotOptimise.observe()
    n

// Calls that the compiler makes, and calls to C functions that don't allocate.
primitive Calls
  fun \noalloc\ boxes(a: Any val, b: Any val): Bool =>
    a is b

  fun \noalloc\ digests(a: Any val, b: Any val): Bool =>
    (digestof a) == (digestof b)

  fun \noalloc\ strings(a: String, b: String): Bool =>
    (a == b) and (a.hash() == b.hash())

  fun \noalloc\ contains(a: Array[String], s: String): Bool =>
    _contains(a, s)

  fun _contains(a: Array[String], s: String): Bool =>
    var i: USize = 0
    while i < a.size() do
      try
        if a(i)? == s then return true end
      end
      i = i + 1
    end
    false

  fun \noalloc\ tangent(x: F64): F64 =>
    x.tan()

  fun \noalloc\ other_package(n: U64): Bool =>
    (Big(n) != n) and (Marked(n) == (n + n))

// Each.fold is in another package and calls the lambda that it gets. The
// methods that `any` can run call it too.
primitive Folded
  fun \noalloc\ sum(n: U64): U64 =>
    Each.fold(n, {(s, x) => s + x })

  fun \noalloc\ any(f: Fold, n: U64): U64 => _any(f, n)

  fun _any(f: Fold, n: U64): U64 => f(n)

trait val Fold
  fun apply(n: U64): U64

primitive Sums is Fold
  fun apply(n: U64): U64 => Each.fold(n, {(s, x) => s + x + 1 })
primitive Products is Fold
  fun apply(n: U64): U64 => Each.fold(n, {(s, x) => s + (x * x) })
primitive Fold3 is Fold
  fun apply(n: U64): U64 => Each.fold(n, {(s, x) => s + 3 })
primitive Fold4 is Fold
  fun apply(n: U64): U64 => Each.fold(n, {(s, x) => s + 4 })
primitive Fold5 is Fold
  fun apply(n: U64): U64 => Each.fold(n, {(s, x) => s + 5 })

primitive BorrowMine is Borrow
  fun run(b: Borrowed): U64 => b.n + 11

primitive Lends
  fun \noalloc\ directly(n: U64): U64 =>
    BorrowMarked(BorrowMine, Borrowed(n))

  fun \noalloc\ through_helper(n: U64): U64 =>
    BorrowHelper(BorrowMine, Borrowed(n))

  fun \noalloc\ job(j: BorrowJob, n: U64): U64 => _job(j, n)

  fun _job(j: BorrowJob, n: U64): U64 => j.job(n)

  // On a 32-bit target the number needs a box, and with --thin-lto that one can
  // stay on the heap.
  fun \noalloc\ number(n: U32): USize =>
    ifdef ilp32 then n.hash() else BorrowHash(n) end

actor Main
  var _count: U64 = 0

  new create(env: Env) =>
    let n = env.args.size().u64() + 3
    env.out.print(_sum(n).string())
    let acc = Accumulator(n)
    acc.add(4)
    env.out.print(acc.total.string())
    let names = ["a"; "b"]
    try
      _put(names, 0, "c")?
      env.out.print(names(0)?)
    end
    let slot: Slot ref = Slot
    env.out.print(_store(slot, slot.p).string())
    env.out.print((_addr(slot.p) == slot.p.usize()).string())
    let text: String = n.string()
    env.out.print(Calls.boxes(n, n).string())
    env.out.print(Calls.boxes((n, text), (n, text)).string())
    env.out.print(Calls.digests((n, text), (n, text)).string())
    env.out.print(Calls.strings(text, "4").string())
    env.out.print(Calls.contains(["3"; "4"], text).string())
    env.out.print((Calls.tangent(n.f64()) > 1).string())
    env.out.print(Calls.other_package(n).string())
    env.out.print(Tuples.capture((text, n)).string())
    env.out.print(Tuples.capture_maybe((text, n)).string())
    env.out.print(Tuples.capture_elements((None, n)).string())
    env.out.print(Tuples.dont_care((n, n)).string())
    bump(n)
    Worker.run()
    let sink: Sink = Receiver
    sink.put("x")
    let sized = Sized(n)
    let shapes: Array[Shape] = [Triangle; Square; Circle; sized; Unit]
    for shape in shapes.values() do
      env.out.print(
        "area " + Shapes.area(shape).string() +
        ", checked " + Shapes.checked(shape).string() +
        ", chained " + Shapes.chained(shape).string() +
        ", moved " + Shapes.moved(shape).string() +
        ", is a square " + Shapes.matches(shape, Square).string())
    end
    env.out.print("in union " + Shapes.in_union(sized).string())
    let named: Array[(Shape & Named)] = [Star; Moon; Sun; Cloud; Rain]
    for shape in named.values() do
      env.out.print("in intersection " + Shapes.in_intersection(shape).string())
    end
    env.out.print("plot " + Plot.area(n).string())
    let checked: Checked =
      match n
      | 1 => Unchecked
      | 2 => Unchecked2
      | 3 => Unchecked3
      | 4 => Unchecked4
      else Unchecked5
      end
    env.out.print("check " + Few.check(checked, n).string())
    let bare: Bare = if n > 4 then Bare1 else Bare2 end
    env.out.print("bare " + Few.bare(bare, n).string())
    let paired: Paired =
      match n
      | 1 => Second
      | 2 => First
      | 3 => Third
      | 4 => Fourth
      else Fifth
      end
    env.out.print("pair " + Few.pair(paired, n).string())
    env.out.print("unused " + Few.unused(None).string())
    env.out.print("first step " + Steps.first(n).string() + " " +
      Steps.direct(n).string())
    let steps: Array[Step] = [Step1; Step2; Step3; Step4; Step5]
    for step in steps.values() do
      env.out.print("step " + Steps.any(step, n).string())
    end
    env.out.print("opaque " + Opaque(n).string())
    env.out.print("inlined " + (Inlined(n) + CallsInlined(n)).string())
    VirtualTargets.print(env.out, n.u128() + 6)
    env.out.print("folded " + Folded.sum(n).string() + " " +
      Folded.any(if n > 9 then Sums else Products end, n).string())
    env.out.print("lent " + Lends.directly(n).string() + " " +
      Lends.through_helper(n).string())
    let borrows =
      [as Borrow: Borrow1; Borrow2; Borrow3; Borrow4; Borrow5; BorrowMine]
    for borrow in borrows.values() do
      env.out.print("borrow " + BorrowMarked(borrow, Borrowed(n)).string() +
        " " + BorrowHelper(borrow, Borrowed(n)).string())
    end
    let jobs =
      [as BorrowJob: BorrowJob1; BorrowJob2; BorrowJob3; BorrowJob4; BorrowJob5]
    for job in jobs.values() do
      env.out.print("job " + Lends.job(job, n).string())
    end
    let hashes =
      [as BorrowHashed: U32(9); U8(3); I32(4); "a"; U16(5); Text("b")]
    var same: USize = 0
    for h in hashes.values() do
      if BorrowHash(h) == h.hash() then same = same + 1 end
    end
    env.out.print("same " + same.string())
    env.out.print("number " + (Lends.number(9) == U32(9).hash()).string())
    for step in Folds.allocating().values() do
      env.out.print("fold " + Each.fold(n, step).string())
    end
    let nested =
      [as NestedJob:
        NestedJob1; NestedJob2; NestedJob3; NestedJob4; NestedJob5
        NestedJob6; NestedJob7; NestedJob8; ImportJob; CrossOpJob
        CrossOp6Job; CrossNoInlineOpJob; ThirdPkgOpJob; BigRunJob
        CrossThreeLevelJob]
    for job in nested.values() do
      env.out.print("nested " + NestedStart(job, n).string() + " " +
        job.job(n + 200).string())
    end
    env.out.print("nested " + NestedDirect(n).string() + " " +
      NestedDirect.checked(n + 2).string())
    for op in
      [as NestedOp:
        NestedOp1; NestedOp2; NestedOp3; NestedOp4; NestedOp5; NestedOp6
        NestedOp7; ImportOp; ThirdPkgOp].values()
    do
      env.out.print("nested " + NestedRun(op, NestedBox(n)).string())
    end
    for mid in
      [as MidOp: MidOp1; MidOp2; MidOp3; MidOp4; MidOp5; ImportMidOp].values()
    do
      env.out.print("mid " + MidRun(mid, n).string())
    end
    for job in
      [as CycleJob:
        CycleSelf; CycleMutualA; CycleMutualB; CycleHelper; CycleLeaf].values()
    do
      env.out.print("cycle " + CycleStart(job, n).string())
    end
    env.out.print("cycle " + CycleEntry(n).string())
    for job in
      [as BoxedJob:
        BoxedJob1; BoxedJob2; BoxedJob3; BoxedJob4; BoxedJob5
        BoxedJob6].values()
    do
      env.out.print("boxed " + BoxedStart(job, NestedBox(n)).string())
    end
    env.out.print("boxed " + BoxedCaller.direct(n).string() + " " +
      BoxedCaller.via_helper(n).string() + " " +
      BoxedCaller.via_param(NestedBox(n)).string() + " " +
      BoxedCaller.via_param_helper(NestedBox(n)).string())
    for job in
      [as CrossJob:
        CrossJob1; CrossJob2; CrossJob3; CrossJob4; CrossCycleJob].values()
    do
      env.out.print("cross " + CrossStart(job, n).string())
    end
    env.out.print("cross " + DirectCrossOp(n).string() + " " +
      DirectNoInlineCross(n).string() + " " +
      CrossFooCaller(n).string() + " " + CrossMainCaller(n).string())
    NeedsFFI(env.out)
    env.out.print("passed " + PassedCalls.take(n).string() + " " +
      PassedCalls.take_noinline(n).string() + " " +
      PassedCalls.mutate_noinline(n).string() + " " +
      PassedCalls.take_nested(n).string() + " " +
      PassedCalls.take_nested_noinline(n).string() + " " +
      PassedCalls.give(n).string() + " " +
      PassedCalls.give_one(n).string() + " " +
      PassedCalls.give_one(n + 2).string() + " " +
      PassedCalls.keep(Keeper, n).string() + " " +
      PassedCalls.next(Keeper, n).string())
    // Exercise all implementers so calls go through vtables.
    var cross_sink: U64 = 0
    for op in
      [as CrossNoAllocOp:
        CrossNoAllocOp1; CrossNoAllocOp2; CrossNoAllocOp3
        CrossNoAllocOp4; CrossNoAllocOp5].values()
    do
      cross_sink = cross_sink + op.run(CrossThinBox(1))
    end
    for op in
      [as CrossMixedOp:
        CrossMixedNoAlloc; CrossMixedPlain1; CrossMixedPlain2
        CrossMixedPlain3; CrossMixedPlain4].values()
    do
      cross_sink = cross_sink + op.run(CrossThinBox(1))
    end
    for op in
      [as CrossDetOp:
        CrossDetOp1; CrossDetOp2; CrossDetOp3
        CrossDetOp4; CrossDetOp5].values()
    do
      cross_sink = cross_sink + CrossDetRun(op, CrossThinBox(1))
    end
    for j in
      [as CrossDetJob:
        CrossDetJob1; CrossDetJob2; CrossDetJob3; CrossDetJob4
        CrossDetJob5; CrossDetNoInlineJob; SamePkgDetJob].values()
    do
      cross_sink = cross_sink + CrossDetStart(j, CrossThinBox(1))
    end
    for j in
      [as CrossTwoHopJob:
        CrossTwoHopJob1; CrossTwoHopJob2; CrossTwoHopJob3
        CrossTwoHopJob4; CrossTwoHopJob5; SamePkgTwoHopJob].values()
    do
      cross_sink =
        cross_sink + CrossTwoHopStart(j, CrossDetOp1, CrossThinBox(1))
    end
    for op in
      [as CrossBareOp:
        CrossBareOp1; CrossBareOp2; CrossBareOp3; CrossBareOp4
        CrossBareOp5; CrossBareNoInline].values()
    do
      cross_sink = cross_sink + op.run(CrossThinBox(1))
    end
    for op in
      [as CrossNoInlineTrait:
        CrossNoInlineImpl1; CrossNoInlineImpl2; CrossNoInlineImpl3
        CrossNoInlineImpl4; CrossNoInlineImpl5].values()
    do
      cross_sink = cross_sink + op.run(CrossThinBox(1))
    end
    for o in
      [as CrossNoInlineOuter:
        CrossNoInlineOuter1; CrossNoInlineOuterDetNI
        CrossNoInlineOuterHelper; CrossNoInlineOuterRecHelper
        CrossNoInlineOuterTwoHop; CrossNoInlineOuterMixTR
        CrossNoInlineOuterMidTrait; CrossNoInlineOuterAllNA1
        CrossNoInlineOuterAllNA2; CrossNoInlineOuterMixClean
        CrossNoInlineOuterAlloc].values()
    do
      cross_sink = cross_sink + o.job(CrossThinBox(1))
    end
    for a in
      [as CrossAllNA:
        CrossAllNA1; CrossAllNA2; CrossAllNA3; CrossAllNA4; CrossAllNA5]
        .values()
    do
      cross_sink = cross_sink + CrossAllNAStart(a, CrossThinBox(1))
    end
    for m in
      [as CrossMixClean:
        CrossMixCleanNA; CrossMixCleanPlain1; CrossMixCleanPlain2
        CrossMixCleanPlain3; CrossMixCleanPlain4].values()
    do
      cross_sink = cross_sink + CrossMixCleanStart(m, CrossThinBox(1))
    end
    for op in
      [as CrossPeekOp:
        CrossPeekOp1; CrossPeekOp2; CrossPeekOp3
        CrossPeekOp4; CrossPeekOp5].values()
    do
      cross_sink = cross_sink + op.run(CrossThinBox(1))
    end
    for m in
      [as CrossMixTR:
        CrossMixTRNoAlloc; CrossMixTRDetNI; CrossMixTRPlain1
        CrossMixTRPlain2; CrossMixTRPlain3].values()
    do
      cross_sink = cross_sink + CrossMixTRStart(m, CrossThinBox(1))
    end
    for s in
      [as CrossTwoStepNI:
        CrossTwoStepNI1; CrossTwoStepNI2; CrossTwoStepNI3
        CrossTwoStepNI4; CrossTwoStepNI5].values()
    do
      cross_sink =
        cross_sink + CrossTwoStepNIStart(s, CrossDetOp1, CrossThinBox(1))
    end
    for o in
      [as CrossNoInlineTuple:
        CrossNoInlineTuple1; CrossNoInlineTuple2; CrossNoInlineTuple3
        CrossNoInlineTuple4; CrossNoInlineTuple5].values()
    do
      cross_sink = cross_sink + o.job((CrossThinBox(1), 2))
    end
    for o in
      [as CrossNoInlineMidTrait:
        CrossNoInlineMidTrait1; CrossNoInlineMidTrait2
        CrossNoInlineMidTrait3; CrossNoInlineMidTrait4
        CrossNoInlineMidTrait5].values()
    do
      cross_sink = cross_sink + o.job(CrossThinBox(1))
    end
    for o in
      [as CrossMixOuter:
        CrossMixOuter1; CrossMixOuter2; CrossMixOuter3
        CrossMixOuter4; CrossMixOuter5].values()
    do
      cross_sink = cross_sink + o.job(CrossDetJob1, CrossThinBox(1))
    end
    for o in
      [as LocalNoInlineOuter:
        LocalNoInlineOuter1; LocalNoInlineOuter2; LocalNoInlineOuter3
        LocalNoInlineOuter4; LocalNoInlineOuter5].values()
    do
      cross_sink = cross_sink + LocalNoInlineOuterStart(o, CrossThinBox(1))
    end
    for j in
      [as LocalCycNoInline:
        LocalCycNoInline1; LocalCycNoInline2; LocalCycNoInline3
        LocalCycNoInline4; LocalCycNoInline5].values()
    do
      cross_sink = cross_sink + LocalCycNoInlineStart(j, CrossThinBox(4))
    end
    for l in
      [as LocalMixCallerVT:
        LocalMixCallerVT1; LocalMixCallerVT2; LocalMixCallerVT3
        LocalMixCallerVT4; LocalMixCallerVT5].values()
    do
      cross_sink = cross_sink + l.call_it(CrossDetJob1, CrossThinBox(1))
    end
    var unv_sum: U64 = 0
    for v in
      [as LocalUnvVT:
        LocalUnvVT1; LocalUnvVT2; LocalUnvVT3
        LocalUnvVT4; LocalUnvVT5].values()
    do
      unv_sum = unv_sum + CrossThinCalls.local_unv_vt(v, n)
    end
    let bare_buf = Array[U8].init(0, 64)
    let bare_len =
      @snprintf(bare_buf.cpointer(), bare_buf.size(), "%p".cstring(),
        addressof CrossBareOp1.run)
    let bare_n =
      if bare_len > 0 then bare_len.usize().min(bare_buf.size() - 1) else 0 end
    let bare_main_str = recover trn String(bare_n) end
    var bi: USize = 0
    while bi < bare_n do
      try bare_main_str.push(bare_buf(bi)?) end
      bi = bi + 1
    end
    let bare_addr_same =
      (bare_n > 0) and ((consume bare_main_str) == CrossBareUtil.addr_str())
    env.out.print("cross_thin " +
      CrossThinCalls.noalloc_trait(n).string() + " " +
      CrossThinCalls.mixed_trait(n).string() + " " +
      CrossThinCalls.det_import(n).string() + " " +
      CrossThinCalls.det_samepkg(n).string() + " " +
      CrossThinCalls.det_noinline(n).string() + " " +
      CrossThinCalls.two_hop_import(n).string() + " " +
      CrossThinCalls.two_hop_samepkg(n).string() + " " +
      CrossThinCalls.bare_virtual(n).string() + " " +
      CrossThinCalls.bare_noinline(n).string() + " " +
      bare_addr_same.string() + " " +
      CrossThinCalls.noinline_tuple(n).string() + " " +
      CrossThinCalls.noinline_scalar(n).string() + " " +
      CrossThinCalls.noinline_two_hop(n).string() + " " +
      CrossThinCalls.noinline_virtual(n).string() + " " +
      unv_sum.string() + " " +
      (cross_sink > 0).string())
    let peek_op: CrossPeekOp =
      if n == 4 then CrossPeekOp1 else CrossPeekOp2 end
    env.out.print("cross_thin_tr " +
      CrossThinCalls.noinline_vt_det(n).string() + " " +
      CrossThinCalls.noinline_vt_det_noinline(n).string() + " " +
      CrossThinCalls.noinline_vt_helper(n).string() + " " +
      CrossThinCalls.noinline_vt_rec_helper(n).string() + " " +
      CrossThinCalls.noinline_vt_tuple(n).string() + " " +
      CrossThinCalls.noinline_vt_two_hop(n).string() + " " +
      CrossThinCalls.noinline_noalloc_mid(n).string() + " " +
      CrossThinCalls.noinline_noalloc_trait_mid(n).string() + " " +
      CrossThinCalls.same_pkg_noinline_vt(n).string() + " " +
      CrossThinCalls.same_pkg_noinline_cyc(n).string() + " " +
      CrossThinCalls.mix_outer_clean(
        LocalMixCallerVT1, CrossDetJob1, CrossThinBox(2)).string() + " " +
      CrossThinCalls.mix_outer_alloc(n).string() + " " +
      CrossThinCalls.noinline_vt_mix_tr(n).string() + " " +
      CrossThinCalls.noinline_vt_mid_trait(n).string() + " " +
      CrossThinCalls.noinline_vt_all_na1(n).string() + " " +
      CrossThinCalls.noinline_vt_all_na2(n).string() + " " +
      CrossThinCalls.noinline_vt_mix_clean(n).string() + " " +
      CrossThinCalls.exposed_peek(peek_op, CrossThinBox(n)).string() + " " +
      CrossThinCalls.exposed_peek_tuple(
        peek_op, CrossThinBox(n)).string() + " " +
      CrossThinCalls.exposed_peek_two_hop(peek_op, CrossThinBox(n)).string())

  be \noalloc\ bump(n: U64) =>
    _count = n

  fun \noalloc\ _sum(x: U64): U64 =>
    Pair(x, 1).sum()

  fun \noalloc\ _put(a: Array[String], i: USize, v: String) ? =>
    a(i)? = v

  fun \noalloc\ _store(s: Slot, p: Pointer[U8] tag): U32 =>
    s.p = p
    7

  fun \noalloc\ _addr(p: Pointer[U8] tag): USize =>
    p.usize()
