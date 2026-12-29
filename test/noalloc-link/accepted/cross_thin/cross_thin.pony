use @snprintf[I32](str: Pointer[U8] tag, size: USize, fmt: Pointer[U8] tag,
  ...)

class CrossThinBox
  var n: U64

  new create(n': U64) =>
    n = n'

trait val CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64

primitive CrossNoAllocOp1 is CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 10

primitive CrossNoAllocOp2 is CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 20

primitive CrossNoAllocOp3 is CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 30

primitive CrossNoAllocOp4 is CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 40

primitive CrossNoAllocOp5 is CrossNoAllocOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 50

trait val CrossMixedOp
  fun run(b: CrossThinBox box): U64

primitive CrossMixedNoAlloc is CrossMixedOp
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 11

primitive CrossMixedPlain1 is CrossMixedOp
  fun run(b: CrossThinBox box): U64 => b.n + 12

primitive CrossMixedPlain2 is CrossMixedOp
  fun run(b: CrossThinBox box): U64 => b.n + 13

primitive CrossMixedPlain3 is CrossMixedOp
  fun run(b: CrossThinBox box): U64 => b.n + 14

primitive CrossMixedPlain4 is CrossMixedOp
  fun run(b: CrossThinBox box): U64 => b.n + 15

trait val CrossDetOp
  fun run(b: CrossThinBox box): U64

primitive CrossDetOp1 is CrossDetOp
  fun run(b: CrossThinBox box): U64 => b.n + 10

primitive CrossDetOp2 is CrossDetOp
  fun run(b: CrossThinBox box): U64 => b.n + 20

primitive CrossDetOp3 is CrossDetOp
  fun run(b: CrossThinBox box): U64 => b.n + 30

primitive CrossDetOp4 is CrossDetOp
  fun run(b: CrossThinBox box): U64 => b.n + 40

// Without a temporary allocation here, prepare_noalloc_modules downgrades
// CrossDetRun._run to pony.noalloc instead of pony.recorded_call.
primitive CrossDetOp5 is CrossDetOp
  fun run(b: CrossThinBox box): U64 => CrossThinBox(b.n + 50).n

primitive CrossDetRun
  fun \noalloc\ apply(op: CrossDetOp, b: CrossThinBox box): U64 =>
    _run(op, b)

  fun _run(op: CrossDetOp, b: CrossThinBox box): U64 =>
    op.run(b)

trait val CrossDetJob
  fun job(b: CrossThinBox box): U64

primitive CrossDetJob1 is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp1, CrossThinBox(b.n + 1))

primitive CrossDetJob2 is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp2, CrossThinBox(b.n + 2))

primitive CrossDetJob3 is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp3, CrossThinBox(b.n + 3))

primitive CrossDetJob4 is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp4, CrossThinBox(b.n + 4))

primitive CrossDetJob5 is CrossDetJob
  fun job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp5, CrossThinBox(b.n + 5))

primitive CrossDetNoInlineJob is CrossDetJob
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp1, CrossThinBox(b.n + 6))

primitive CrossDetStart
  fun \noalloc\ apply(j: CrossDetJob, b: CrossThinBox box): U64 =>
    _start(j, b)

  fun _start(j: CrossDetJob, b: CrossThinBox box): U64 =>
    j.job(b)

trait val CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64

primitive CrossTwoHopJob1 is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(op, b)

primitive CrossTwoHopJob2 is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp2, CrossThinBox(b.n + 2))

primitive CrossTwoHopJob3 is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp3, CrossThinBox(b.n + 3))

primitive CrossTwoHopJob4 is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp4, CrossThinBox(b.n + 4))

primitive CrossTwoHopJob5 is CrossTwoHopJob
  fun job(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp5, CrossThinBox(b.n + 5))

primitive CrossTwoHopStart
  fun \noalloc\ apply(
    j: CrossTwoHopJob,
    op: CrossDetOp,
    b: CrossThinBox box)
    : U64
  =>
    _start(j, op, b)

  fun _start(j: CrossTwoHopJob, op: CrossDetOp, b: CrossThinBox box): U64 =>
    j.job(op, b)

trait val CrossBareOp
  fun @run(b: CrossThinBox box): U64

primitive CrossBareOp1 is CrossBareOp
  fun @run(b: CrossThinBox box): U64 => b.n + 10

primitive CrossBareOp2 is CrossBareOp
  fun @run(b: CrossThinBox box): U64 => b.n + 20

primitive CrossBareOp3 is CrossBareOp
  fun @run(b: CrossThinBox box): U64 => b.n + 30

primitive CrossBareOp4 is CrossBareOp
  fun @run(b: CrossThinBox box): U64 => b.n + 40

primitive CrossBareOp5 is CrossBareOp
  fun @run(b: CrossThinBox box): U64 => b.n + 50

primitive CrossBareNoInline is CrossBareOp
  fun \noinline\ @run(b: CrossThinBox box): U64 => b.n + 60

primitive CrossBareUtil
  fun \noinline\ @take_tuple(t: (CrossThinBox box, U64)): U64 =>
    t._1.n + t._2

  fun \noinline\ addr_str(): String =>
    let buf = Array[U8].init(0, 64)
    let len =
      @snprintf(buf.cpointer(), buf.size(), "%p".cstring(),
        addressof CrossBareOp1.run)
    let n = if len > 0 then len.usize().min(buf.size() - 1) else 0 end
    let out = recover trn String(n) end
    var i: USize = 0
    while i < n do
      try out.push(buf(i)?) end
      i = i + 1
    end
    consume out

primitive CrossNoInlineCallee
  fun \noalloc, noinline\ take_tuple(t: (CrossThinBox box, U64)): U64 =>
    t._1.n + t._2

  fun \noalloc, noinline\ take_scalar(b: CrossThinBox box, k: U64): U64 =>
    b.n + k

  fun \noalloc, noinline\ take_two_hop(t: (CrossThinBox box, U64)): U64 =>
    take_tuple((t._1, t._2 + 1))

trait val CrossNoInlineTrait
  fun \noalloc\ run(b: CrossThinBox box): U64

primitive CrossNoInlineImpl1 is CrossNoInlineTrait
  fun \noalloc, noinline\ run(b: CrossThinBox box): U64 => b.n + 10

primitive CrossNoInlineImpl2 is CrossNoInlineTrait
  fun \noalloc, noinline\ run(b: CrossThinBox box): U64 => b.n + 20

primitive CrossNoInlineImpl3 is CrossNoInlineTrait
  fun \noalloc, noinline\ run(b: CrossThinBox box): U64 => b.n + 30

primitive CrossNoInlineImpl4 is CrossNoInlineTrait
  fun \noalloc, noinline\ run(b: CrossThinBox box): U64 => b.n + 40

primitive CrossNoInlineImpl5 is CrossNoInlineTrait
  fun \noalloc, noinline\ run(b: CrossThinBox box): U64 => b.n + 50
