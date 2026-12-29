// A virtual call in a \noalloc\ method can run one of the jobs. Most jobs pass
// a new object to a \noalloc\ method that makes a virtual call itself. The
// object is on the stack only if LTO inlines that method into the job.
class NestedBox
  var n: U64

  new create(n': U64) =>
    n = n'

trait val NestedOp
  fun run(b: NestedBox): U64

primitive NestedOp1 is NestedOp
  fun run(b: NestedBox): U64 => b.n + 1

// LTO finds out that a call runs this one, but it doesn't inline it.
primitive NestedOp2 is NestedOp
  fun \noinline\ run(b: NestedBox): U64 => b.n * 2

primitive NestedOp3 is NestedOp
  fun run(b: NestedBox): U64 => b.n + 3

primitive NestedOp4 is NestedOp
  fun run(b: NestedBox): U64 => b.n * 4

// Without an object here, ponyc doesn't need to look at the call after LTO.
primitive NestedOp5 is NestedOp
  fun run(b: NestedBox): U64 => NestedBox(b.n * 5).n

// Non-allocating NestedOp on the way to MidRun: must stay localized when
// imported into another package rather than being detached.
primitive NestedOp6 is NestedOp
  fun run(b: NestedBox): U64 => MidRun(MidOp2, b.n)

// Versioned allocating NestedOp in the same package as NestedJob1..6:
// NestedRun must stay inlineable when NestedJob1..6 pass a new NestedBox.
primitive NestedOp7 is NestedOp
  fun run(b: NestedBox): U64 => NestedRun(NestedOp1, NestedBox(b.n))

primitive NestedRun
  fun \noalloc\ apply(op: NestedOp, b: NestedBox): U64 => _run(op, b)

  fun _run(op: NestedOp, b: NestedBox): U64 => op.run(b)

// A larger cross-package \noalloc\ method imported into nested_import and
// inlined by LTO so HeapToStack can stack-allocate `b`.
primitive BigRun
  fun \noalloc\ apply(op: NestedOp, b: NestedBox): U64 =>
    var x = b.n
    x = (x * 3) xor (x.rotl(1) + 1)
    x = (x * 5) xor (x.rotl(2) + 2)
    x = (x * 7) xor (x.rotl(3) + 3)
    x = (x * 9) xor (x.rotl(4) + 4)
    x = (x * 11) xor (x.rotl(5) + 5)
    x = (x * 13) xor (x.rotl(6) + 6)
    x = (x * 15) xor (x.rotl(7) + 7)
    x = (x * 17) xor (x.rotl(8) + 8)
    x = (x * 19) xor (x.rotl(9) + 9)
    x = (x * 21) xor (x.rotl(10) + 10)
    _run(op, b) + (x and 1)

  fun _run(op: NestedOp, b: NestedBox): U64 => op.run(b)

primitive NoInlineRun
  fun \noalloc, noinline\ apply(n: U64): U64 => n + 1

trait val NestedJob
  fun job(n: U64): U64

primitive NestedJob1 is NestedJob
  fun job(n: U64): U64 => NestedRun(NestedOp1, NestedBox(n))

primitive NestedJob2 is NestedJob
  fun job(n: U64): U64 => NestedRun(NestedOp2, NestedBox(n))

primitive NestedJob3 is NestedJob
  fun job(n: U64): U64 => _next(n)

  fun _next(n: U64): U64 =>
    if n > 100 then _next(n - 7) else NestedRun(NestedOp3, NestedBox(n)) end

primitive NestedJob4 is NestedJob
  fun job(n: U64): U64 =>
    if n > 100 then job(n - 7) else NestedRun(NestedOp4, NestedBox(n)) end

// These two call each other. The \noinline\ keeps the direct calls.
primitive NestedJob5 is NestedJob
  fun \noinline\ job(n: U64): U64 =>
    if n > 5 then NestedJob6.job(n - 1)
    else NestedRun(NestedOp3, NestedBox(n))
    end

primitive NestedJob6 is NestedJob
  fun \noinline\ job(n: U64): U64 =>
    if n > 5 then NestedJob5.job(n - 1)
    else NestedRun(NestedOp4, NestedBox(n))
    end

primitive NestedJob7 is NestedJob
  fun job(n: U64): U64 => n

// Same-module three-level nesting: both NestedJob8 and MidOp1 are versioned
// virtual targets in this package.
trait val MidOp
  fun mid(n: U64): U64

primitive MidOp1 is MidOp
  fun mid(n: U64): U64 => NestedRun(NestedOp1, NestedBox(n))

primitive MidOp2 is MidOp
  fun mid(n: U64): U64 => n + 2

primitive MidOp3 is MidOp
  fun mid(n: U64): U64 => n + 3

primitive MidOp4 is MidOp
  fun mid(n: U64): U64 => n + 4

primitive MidOp5 is MidOp
  fun mid(n: U64): U64 => n + 5

primitive MidRun
  fun \noalloc\ apply(op: MidOp, n: U64): U64 => _run(op, n)

  fun _run(op: MidOp, n: U64): U64 => op.mid(n)

primitive NestedJob8 is NestedJob
  fun job(n: U64): U64 => MidRun(MidOp1, n)

// Virtual targets that reach themselves (or each other) through a \noalloc\
// method.
trait val CycleJob
  fun job(n: U64): U64

primitive CycleStart
  fun \noalloc\ apply(j: CycleJob, n: U64): U64 => _start(j, n)

  fun _start(j: CycleJob, n: U64): U64 => j.job(n)

primitive CycleSelf is CycleJob
  fun job(n: U64): U64 =>
    if n > 0 then CycleStart(CycleSelf, n / 2)
    else NestedRun(NestedOp1, NestedBox(n))
    end

primitive CycleMutualA is CycleJob
  fun job(n: U64): U64 =>
    if n > 0 then CycleStart(CycleMutualB, n - 1)
    else NestedRun(NestedOp1, NestedBox(n))
    end

primitive CycleMutualB is CycleJob
  fun job(n: U64): U64 =>
    if n > 0 then CycleStart(CycleMutualA, n - 1)
    else NestedRun(NestedOp3, NestedBox(n))
    end

primitive CycleHelper is CycleJob
  fun job(n: U64): U64 => _step(n)

  fun _step(n: U64): U64 =>
    if n > 0 then CycleStart(CycleHelper, n / 2)
    else NestedRun(NestedOp1, NestedBox(n))
    end

primitive CycleLeaf is CycleJob
  fun job(n: U64): U64 => n + 10

primitive CycleEntry
  fun \noalloc\ apply(n: U64): U64 => _go(CycleSelf, n)

  fun _go(j: CycleJob, n: U64): U64 => CycleStart(j, n)

// Box-passing \noalloc\ callers alongside cyclic virtual targets, including a
// helper shared between a versioned target and a \noalloc\ caller.
trait val BoxedJob
  fun job(b: NestedBox): U64

primitive BoxedStart
  fun \noalloc\ apply(j: BoxedJob, b: NestedBox): U64 => _start(j, b)

  fun _start(j: BoxedJob, b: NestedBox): U64 => j.job(b)

primitive BoxedShared
  fun apply(j: BoxedJob, b: NestedBox): U64 => BoxedStart(j, b)

primitive BoxedJob1 is BoxedJob
  fun job(b: NestedBox): U64 =>
    if b.n > 1 then
      b.n = b.n / 2
      BoxedStart(BoxedJob1, b)
    else
      NestedRun(NestedOp1, NestedBox(b.n))
    end

primitive BoxedJob2 is BoxedJob
  fun job(b: NestedBox): U64 =>
    if b.n > 1 then
      b.n = b.n / 2
      BoxedShared(BoxedJob1, b)
    else
      NestedRun(NestedOp3, NestedBox(b.n))
    end

primitive BoxedJob3 is BoxedJob
  fun job(b: NestedBox): U64 => b.n + 3

primitive BoxedJob4 is BoxedJob
  fun job(b: NestedBox): U64 => b.n + 4

primitive BoxedJob5 is BoxedJob
  fun job(b: NestedBox): U64 => b.n + 5

primitive BoxedJob6 is BoxedJob
  fun job(b: NestedBox): U64 => BoxedStart(BoxedJob5, NestedBox(b.n + 1))

primitive BoxedCaller
  fun \noalloc\ direct(n: U64): U64 => BoxedStart(BoxedJob5, NestedBox(n))

  fun \noalloc\ via_helper(n: U64): U64 => BoxedShared(BoxedJob5, NestedBox(n))

  fun \noalloc\ via_param(b: NestedBox): U64 => BoxedStart(BoxedJob1, b)

  fun \noalloc\ via_param_helper(b: NestedBox): U64 => BoxedShared(BoxedJob1, b)

// Cross-package \noalloc\ entry point used by a cyclic virtual target in
// nested_import.
trait val CrossJob
  fun job(n: U64): U64

primitive CrossStart
  fun \noalloc\ apply(j: CrossJob, n: U64): U64 => _start(j, n)

  fun _start(j: CrossJob, n: U64): U64 => j.job(n)

primitive CrossJob1 is CrossJob
  fun job(n: U64): U64 => n + 1

primitive CrossJob2 is CrossJob
  fun job(n: U64): U64 => n + 2

primitive CrossJob3 is CrossJob
  fun job(n: U64): U64 => n + 3

primitive CrossJob4 is CrossJob
  fun job(n: U64): U64 => n + 4

// Direct calls of the jobs, from code that isn't checked and code that is.
primitive NestedDirect
  fun \noinline\ apply(n: U64): U64 =>
    NestedJob5.job(n) + NestedJob6.job(n)

  fun \noalloc, noinline\ checked(n: U64): U64 =>
    NestedJob5.job(n) + NestedJob6.job(n)
