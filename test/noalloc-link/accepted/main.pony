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

// These calls go through the vtable with fewer implementers.
trait val Checked
  fun \noalloc\ check(x: U64): U64 ?

class val Unchecked is Checked
  fun \noalloc\ check(x: U64): U64 => x + 1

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
    env.out.print("check " + Few.check(Unchecked, n).string())
    let bare: Bare = if n > 4 then Bare1 else Bare2 end
    env.out.print("bare " + Few.bare(bare, n).string())
    let paired: Paired = if n > 4 then First else Second end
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
