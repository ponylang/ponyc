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

primitive CrossNoInlineOuterUtil
  fun \noinline\ fwd(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

  fun rec_fwd(b: CrossThinBox box, k: U64): U64 =>
    if k > 0 then
      1 + rec_fwd(b, k - 1)
    else
      CrossDetStart(CrossDetJob1, b)
    end

trait val CrossNoInlineOuter
  fun job(b: CrossThinBox box): U64

primitive CrossNoInlineOuter1 is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive CrossNoInlineOuterDetNI is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetNoInlineJob, b)

primitive CrossNoInlineOuterHelper is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossNoInlineOuterUtil.fwd(b)

primitive CrossNoInlineOuterRecHelper is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossNoInlineOuterUtil.rec_fwd(b, 2)

primitive CrossNoInlineOuterTwoHop is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossTwoHopStart(CrossTwoHopJob1, CrossDetOp1, b)

primitive CrossNoInlineOuterAlloc is CrossNoInlineOuter
  fun job(b: CrossThinBox box): U64 =>
    CrossThinBox(b.n + 5).n

trait val CrossNoInlineTuple
  fun job(t: (CrossThinBox box, U64)): U64

primitive CrossNoInlineTuple1 is CrossNoInlineTuple
  fun \noinline\ job(t: (CrossThinBox box, U64)): U64 =>
    CrossDetStart(CrossDetJob1, t._1) + t._2

primitive CrossNoInlineTuple2 is CrossNoInlineTuple
  fun job(t: (CrossThinBox box, U64)): U64 => t._1.n + t._2 + 2

primitive CrossNoInlineTuple3 is CrossNoInlineTuple
  fun job(t: (CrossThinBox box, U64)): U64 => t._1.n + t._2 + 3

primitive CrossNoInlineTuple4 is CrossNoInlineTuple
  fun job(t: (CrossThinBox box, U64)): U64 => t._1.n + t._2 + 4

primitive CrossNoInlineTuple5 is CrossNoInlineTuple
  fun job(t: (CrossThinBox box, U64)): U64 =>
    CrossThinBox(t._1.n + 5).n + t._2

primitive CrossNoInlineMidCallee
  fun \noalloc, noinline\ job(b: CrossThinBox box): U64 =>
    _mid(CrossDetJob1, b)

  fun _mid(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossDetStart(j, b)

trait val CrossNoInlineMidTrait
  fun \noalloc\ job(b: CrossThinBox box): U64

primitive CrossNoInlineMidTrait1 is CrossNoInlineMidTrait
  fun \noalloc, noinline\ job(b: CrossThinBox box): U64 =>
    _mid(CrossDetJob1, b)

  fun _mid(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossDetStart(j, b)

primitive CrossNoInlineMidTrait2 is CrossNoInlineMidTrait
  fun \noalloc\ job(b: CrossThinBox box): U64 => b.n + 2

primitive CrossNoInlineMidTrait3 is CrossNoInlineMidTrait
  fun \noalloc\ job(b: CrossThinBox box): U64 => b.n + 3

primitive CrossNoInlineMidTrait4 is CrossNoInlineMidTrait
  fun \noalloc\ job(b: CrossThinBox box): U64 => b.n + 4

primitive CrossNoInlineMidTrait5 is CrossNoInlineMidTrait
  fun \noalloc\ job(b: CrossThinBox box): U64 => b.n + 5

trait val CrossMixOuter
  fun job(j: CrossDetJob, b: CrossThinBox box): U64

primitive CrossMixOuter1 is CrossMixOuter
  fun \noinline\ job(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossDetRun(CrossDetOp1, CrossThinBox(1)) + CrossDetStart(j, b)

primitive CrossMixOuter2 is CrossMixOuter
  fun \noinline\ job(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive CrossMixOuter3 is CrossMixOuter
  fun job(j: CrossDetJob, b: CrossThinBox box): U64 => b.n + 3

primitive CrossMixOuter4 is CrossMixOuter
  fun job(j: CrossDetJob, b: CrossThinBox box): U64 => b.n + 4

primitive CrossMixOuter5 is CrossMixOuter
  fun job(j: CrossDetJob, b: CrossThinBox box): U64 =>
    CrossThinBox(b.n + 5).n

trait val CrossMixTR
  fun run(b: CrossThinBox box): U64

primitive CrossMixTRNoAlloc is CrossMixTR
  fun \noalloc\ run(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive CrossMixTRDetNI is CrossMixTR
  fun \noinline\ run(b: CrossThinBox box): U64 =>
    b.n + 21

primitive CrossMixTRPlain1 is CrossMixTR
  fun run(b: CrossThinBox box): U64 => b.n + 22

primitive CrossMixTRPlain2 is CrossMixTR
  fun run(b: CrossThinBox box): U64 => b.n + 23

primitive CrossMixTRPlain3 is CrossMixTR
  fun run(b: CrossThinBox box): U64 => CrossThinBox(b.n + 25).n

primitive CrossMixTRStart
  fun \noalloc\ apply(m: CrossMixTR, b: CrossThinBox box): U64 =>
    _start(m, b)

  fun _start(m: CrossMixTR, b: CrossThinBox box): U64 =>
    m.run(b)

primitive CrossNoInlineOuterMixTR is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossMixTRStart(CrossMixTRDetNI, b)

trait val CrossTwoStepNI
  fun step(op: CrossDetOp, b: CrossThinBox box): U64

primitive CrossTwoStepNI1 is CrossTwoStepNI
  fun \noinline\ step(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossDetRun(op, b) + op.run(b)

primitive CrossTwoStepNI2 is CrossTwoStepNI
  fun step(op: CrossDetOp, b: CrossThinBox box): U64 => b.n + 2

primitive CrossTwoStepNI3 is CrossTwoStepNI
  fun step(op: CrossDetOp, b: CrossThinBox box): U64 => b.n + 3

primitive CrossTwoStepNI4 is CrossTwoStepNI
  fun step(op: CrossDetOp, b: CrossThinBox box): U64 => b.n + 4

primitive CrossTwoStepNI5 is CrossTwoStepNI
  fun step(op: CrossDetOp, b: CrossThinBox box): U64 =>
    CrossThinBox(b.n + 5).n

primitive CrossTwoStepNIStart
  fun \noalloc\ apply(
    s: CrossTwoStepNI,
    op: CrossDetOp,
    b: CrossThinBox box)
    : U64
  =>
    _start(s, op, b)

  fun _start(s: CrossTwoStepNI, op: CrossDetOp, b: CrossThinBox box): U64 =>
    s.step(op, b)

primitive CrossNoInlineMidTraitStart
  fun \noalloc\ apply(m: CrossNoInlineMidTrait, b: CrossThinBox box): U64 =>
    _start(m, b)

  fun _start(m: CrossNoInlineMidTrait, b: CrossThinBox box): U64 =>
    m.job(b)

primitive CrossNoInlineOuterMidTrait is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossNoInlineMidTraitStart(CrossNoInlineMidTrait1, b)

trait val CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64

primitive CrossAllNA1 is CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive CrossAllNA2 is CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 2

primitive CrossAllNA3 is CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 3

primitive CrossAllNA4 is CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 4

primitive CrossAllNA5 is CrossAllNA
  fun \noalloc\ run(b: CrossThinBox box): U64 => b.n + 5

primitive CrossAllNAStart
  fun \noalloc\ apply(a: CrossAllNA, b: CrossThinBox box): U64 =>
    _start(a, b)

  fun _start(a: CrossAllNA, b: CrossThinBox box): U64 =>
    a.run(b)

primitive CrossNoInlineOuterAllNA1 is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossAllNAStart(CrossAllNA1, b)

primitive CrossNoInlineOuterAllNA2 is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossAllNAStart(CrossAllNA2, b)

trait val CrossMixClean
  fun run(b: CrossThinBox box): U64

primitive CrossMixCleanNA is CrossMixClean
  fun \noalloc\ run(b: CrossThinBox box): U64 =>
    CrossDetStart(CrossDetJob1, b)

primitive CrossMixCleanPlain1 is CrossMixClean
  fun \noinline\ run(b: CrossThinBox box): U64 => b.n + 31

primitive CrossMixCleanPlain2 is CrossMixClean
  fun run(b: CrossThinBox box): U64 => b.n + 32

primitive CrossMixCleanPlain3 is CrossMixClean
  fun run(b: CrossThinBox box): U64 => b.n + 33

primitive CrossMixCleanPlain4 is CrossMixClean
  fun run(b: CrossThinBox box): U64 => b.n + 34

primitive CrossMixCleanStart
  fun \noalloc\ apply(m: CrossMixClean, b: CrossThinBox box): U64 =>
    _start(m, b)

  fun _start(m: CrossMixClean, b: CrossThinBox box): U64 =>
    m.run(b)

primitive CrossNoInlineOuterMixClean is CrossNoInlineOuter
  fun \noinline\ job(b: CrossThinBox box): U64 =>
    CrossMixCleanStart(CrossMixCleanPlain1, b)

trait val CrossPeekOp
  fun run(b: CrossThinBox box): U64

primitive CrossPeekOp1 is CrossPeekOp
  fun run(b: CrossThinBox box): U64 => b.n + 1

primitive CrossPeekOp2 is CrossPeekOp
  fun run(b: CrossThinBox box): U64 => b.n + 2

primitive CrossPeekOp3 is CrossPeekOp
  fun run(b: CrossThinBox box): U64 => b.n + 3

primitive CrossPeekOp4 is CrossPeekOp
  fun run(b: CrossThinBox box): U64 => b.n + 4

primitive CrossPeekOp5 is CrossPeekOp
  fun run(b: CrossThinBox box): U64 => CrossThinBox(b.n + 5).n

primitive CrossPeek
  fun \noalloc, noinline\ apply(
    a: CrossThinBox box,
    op: CrossPeekOp,
    b: CrossThinBox box)
    : U64
  =>
    a.n + _run(op, b)

  fun _run(op: CrossPeekOp, b: CrossThinBox box): U64 =>
    op.run(b)

primitive CrossPeekTuple
  fun \noalloc, noinline\ apply(
    p: (CrossThinBox box, U64),
    op: CrossPeekOp,
    b: CrossThinBox box)
    : U64
  =>
    p._1.n + p._2 + _run(op, b)

  fun _run(op: CrossPeekOp, b: CrossThinBox box): U64 =>
    op.run(b)

primitive CrossPeekOuter
  fun \noalloc, noinline\ apply(
    a: CrossThinBox box,
    op: CrossPeekOp,
    b: CrossThinBox box)
    : U64
  =>
    CrossPeek(a, op, b) + _run(op, b)

  fun _run(op: CrossPeekOp, b: CrossThinBox box): U64 =>
    op.run(b)
