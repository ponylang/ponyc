use "../nested"
use "../nested_op"

// ThinLTO imports NestedRun and its inner virtual targets into this package.
primitive ImportOp is NestedOp
  fun run(b: NestedBox): U64 => b.n + 6

primitive ImportJob is NestedJob
  fun job(n: U64): U64 => NestedRun(ImportOp, NestedBox(n))

primitive CrossOpJob is NestedJob
  fun job(n: U64): U64 => NestedRun(NestedOp1, NestedBox(n))

primitive CrossOp6Job is NestedJob
  fun job(n: U64): U64 => NestedRun(NestedOp6, NestedBox(n))

primitive CrossNoInlineOpJob is NestedJob
  fun job(n: U64): U64 => NestedRun(NestedOp2, NestedBox(n))

primitive ThirdPkgOpJob is NestedJob
  fun job(n: U64): U64 => NestedRun(ThirdPkgOp, NestedBox(n))

primitive BigRunJob is NestedJob
  fun job(n: U64): U64 => BigRun(NestedOp1, NestedBox(n))

primitive CrossThreeLevelJob is NestedJob
  fun job(n: U64): U64 =>
    if n > 0 then MidRun(ImportMidOp, n)
    else NestedRun(NestedOp1, NestedBox(n))
    end

primitive DirectCrossOp
  fun \noalloc\ apply(n: U64): U64 => NestedRun(NestedOp1, NestedBox(n))

primitive DirectNoInlineCross
  fun \noalloc\ apply(n: U64): U64 => NoInlineRun(n)

// A virtual target in this package reaching itself through a cross-package
// \noalloc\ method, plus a \noalloc\ caller in this package calling it.
primitive CrossCycleJob is CrossJob
  fun job(n: U64): U64 =>
    if n > 0 then CrossStart(CrossCycleJob, n / 2)
    else NestedRun(NestedOp1, NestedBox(n))
    end

primitive CrossFooCaller
  fun \noalloc\ apply(n: U64): U64 => CrossStart(CrossCycleJob, n)
