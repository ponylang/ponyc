// A virtual call in a \noalloc\ method can run one of the jobs. Each job except
// the last passes a new object to a \noalloc\ method that makes a virtual call
// itself. The object is on the stack only if LTO inlines that method into the
// job.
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

primitive NestedRun
  fun \noalloc\ apply(op: NestedOp, b: NestedBox): U64 => _run(op, b)

  fun _run(op: NestedOp, b: NestedBox): U64 => op.run(b)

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

// Direct calls of the jobs, from code that isn't checked and code that is.
primitive NestedDirect
  fun \noinline\ apply(n: U64): U64 =>
    NestedJob5.job(n) + NestedJob6.job(n)

  fun \noalloc, noinline\ checked(n: U64): U64 =>
    NestedJob5.job(n) + NestedJob6.job(n)
