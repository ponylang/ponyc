// Methods that pass an object on through a call to a receiver that is only
// known after inlining. Most of the traits have an implementer that creates an
// object, because that can change which calls LTO keeps.
class KnownBox
  var n: U64

  new create(n': U64) =>
    n = n'

trait val KnownJob
  fun run(b: KnownBox box): U64

primitive KnownJob1 is KnownJob
  fun run(b: KnownBox box): U64 => b.n + 1

primitive KnownJob2 is KnownJob
  fun run(b: KnownBox box): U64 => b.n + 2

primitive KnownJob3 is KnownJob
  fun run(b: KnownBox box): U64 => b.n + 3

primitive KnownJob4 is KnownJob
  fun run(b: KnownBox box): U64 => b.n + 4

primitive KnownJob5 is KnownJob
  fun run(b: KnownBox box): U64 => KnownBox(b.n + 5).n

primitive KnownRun
  fun \noalloc\ apply(j: KnownJob, b: KnownBox box): U64 => _run(j, b)

  fun _run(j: KnownJob, b: KnownBox box): U64 => j.run(b)

// A receiver in a tuple.
primitive KnownTuple
  fun \noalloc\ apply(t: (KnownJob, KnownBox box)): U64 => _run(t)

  fun _run(t: (KnownJob, KnownBox box)): U64 => t._1.run(t._2)

primitive KnownNestedTuple
  fun \noalloc\ apply(t: ((KnownJob, KnownBox box), U64)): U64 => _run(t)

  fun _run(t: ((KnownJob, KnownBox box), U64)): U64 =>
    t._1._1.run(t._1._2) + t._2

// KnownTupleTwoStep calls step with a new tuple that holds the receiver of the
// call that step makes.
trait val KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64

primitive KnownTupleStep1 is KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64 => t._1.run(t._2)

primitive KnownTupleStep2 is KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64 => t._2.n + 2

primitive KnownTupleStep3 is KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64 => t._2.n + 3

primitive KnownTupleStep4 is KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64 => t._2.n + 4

primitive KnownTupleStep5 is KnownTupleStep
  fun step(t: (KnownJob, KnownBox box)): U64 => KnownBox(t._2.n + 5).n

primitive KnownTupleTwoStep
  fun \noalloc\ apply(t: (KnownTupleStep, KnownJob, KnownBox box)): U64 =>
    _run(t)

  fun _run(t: (KnownTupleStep, KnownJob, KnownBox box)): U64 =>
    t._1.step((t._2, t._3))

// Number types are KnownNumbers too. On a 64-bit target, a number of a type of
// 32 bits or less is tagged, so a call on a KnownNumber first tests for a tag.
interface val KnownNumber
  fun u64(): U64

primitive KnownNumber1
  fun u64(): U64 => 1

primitive KnownNumber2
  fun u64(): U64 => 2

primitive KnownNumber3
  fun u64(): U64 => 3

primitive KnownNumber4
  fun u64(): U64 => 4

primitive KnownNumber5
  fun u64(): U64 => KnownBox(5).n

// KnownTagged calls u64 on a KnownNumber and then run on a KnownHeldJob. Each
// run makes a \noalloc\ call of its own.
trait val KnownHeldJob
  fun run(b: KnownBox box): U64

primitive KnownHeldJob1 is KnownHeldJob
  fun run(b: KnownBox box): U64 => KnownRun(KnownJob1, KnownBox(b.n + 1))

primitive KnownHeldJob2 is KnownHeldJob
  fun run(b: KnownBox box): U64 => KnownRun(KnownJob2, KnownBox(b.n + 2))

primitive KnownHeldJob3 is KnownHeldJob
  fun run(b: KnownBox box): U64 => KnownRun(KnownJob3, KnownBox(b.n + 3))

primitive KnownHeldJob4 is KnownHeldJob
  fun run(b: KnownBox box): U64 => KnownRun(KnownJob4, KnownBox(b.n + 4))

primitive KnownHeldJob5 is KnownHeldJob
  fun run(b: KnownBox box): U64 => KnownRun(KnownJob5, KnownBox(b.n + 5))

primitive KnownTagged
  fun \noalloc\ apply(t: KnownNumber, j: KnownHeldJob, b: KnownBox box): U64 =>
    _run(t, j, b)

  fun _run(t: KnownNumber, j: KnownHeldJob, b: KnownBox box): U64 =>
    t.u64() + j.run(b)

// KnownTwoStep calls step, and KnownStep1.step makes a call on its argument l.
trait val KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64

primitive KnownLeaf1 is KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 1

primitive KnownLeaf2 is KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 2

primitive KnownLeaf3 is KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 3

primitive KnownLeaf4 is KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 4

primitive KnownLeaf5 is KnownLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 5

trait val KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64

primitive KnownStep1 is KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64 => l.leaf(b)

primitive KnownStep2 is KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob2, KnownBox(b.n + 2))

primitive KnownStep3 is KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob3, KnownBox(b.n + 3))

primitive KnownStep4 is KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob4, KnownBox(b.n + 4))

primitive KnownStep5 is KnownStep
  fun step(l: KnownLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob5, KnownBox(b.n + 5))

primitive KnownTwoStep
  fun \noalloc\ apply(s: KnownStep, l: KnownLeaf, b: KnownBox box): U64 =>
    _run(s, l, b)

  fun _run(s: KnownStep, l: KnownLeaf, b: KnownBox box): U64 =>
    s.step(l, b)

// Like KnownTwoStep, but KnownHelperStep1.step passes l to a \noalloc\
// function. KnownHelperLeaf and KnownHelperStep are separate from KnownLeaf
// and KnownStep because other calls of a trait's method can change which calls
// LTO keeps.
trait val KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64

primitive KnownHelperLeaf1 is KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 1

primitive KnownHelperLeaf2 is KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 2

primitive KnownHelperLeaf3 is KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 3

primitive KnownHelperLeaf4 is KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 4

primitive KnownHelperLeaf5 is KnownHelperLeaf
  fun \noalloc\ leaf(b: KnownBox box): U64 => b.n + 5

primitive KnownHelperLeafRun
  fun \noalloc\ apply(l: KnownHelperLeaf, b: KnownBox box): U64 => l.leaf(b)

trait val KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64

primitive KnownHelperStep1 is KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64 => KnownHelperLeafRun(l, b)

primitive KnownHelperStep2 is KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob2, KnownBox(b.n + 2))

primitive KnownHelperStep3 is KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob3, KnownBox(b.n + 3))

primitive KnownHelperStep4 is KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob4, KnownBox(b.n + 4))

primitive KnownHelperStep5 is KnownHelperStep
  fun step(l: KnownHelperLeaf, b: KnownBox box): U64 =>
    KnownRun(KnownJob5, KnownBox(b.n + 5))

primitive KnownHelperTwoStep
  fun \noalloc\ apply(
    s: KnownHelperStep,
    l: KnownHelperLeaf,
    b: KnownBox box)
    : U64
  =>
    _run(s, l, b)

  fun _run(s: KnownHelperStep, l: KnownHelperLeaf, b: KnownBox box): U64 =>
    s.step(l, b)

// Like KnownTwoStep, but KnownNoallocStep1.step is \noalloc\ itself. No
// other method has parameters like those of step, because that can change which
// calls LTO keeps.
trait val KnownNoallocStep
  fun step(l: KnownLeaf, b: KnownBox box, n: U16): U64

primitive KnownNoallocStep1 is KnownNoallocStep
  fun \noalloc\ step(l: KnownLeaf, b: KnownBox box, n: U16): U64 =>
    l.leaf(b) + n.u64()

primitive KnownNoallocStep2 is KnownNoallocStep
  fun step(l: KnownLeaf, b: KnownBox box, n: U16): U64 =>
    KnownRun(KnownJob2, KnownBox(b.n + 2))

primitive KnownNoallocStep3 is KnownNoallocStep
  fun step(l: KnownLeaf, b: KnownBox box, n: U16): U64 =>
    KnownRun(KnownJob3, KnownBox(b.n + 3))

primitive KnownNoallocStep4 is KnownNoallocStep
  fun step(l: KnownLeaf, b: KnownBox box, n: U16): U64 =>
    KnownRun(KnownJob4, KnownBox(b.n + 4))

primitive KnownNoallocStep5 is KnownNoallocStep
  fun step(l: KnownLeaf, b: KnownBox box, n: U16): U64 =>
    KnownRun(KnownJob5, KnownBox(b.n + 5))

primitive KnownNoallocTwoStep
  fun \noalloc\ apply(
    s: KnownNoallocStep,
    l: KnownLeaf,
    b: KnownBox box,
    n: U16)
    : U64
  =>
    _run(s, l, b, n)

  fun _run(
    s: KnownNoallocStep,
    l: KnownLeaf,
    b: KnownBox box,
    n: U16)
    : U64
  =>
    s.step(l, b, n)

// A match on a union picks the receiver.
primitive KnownMatchTag
type KnownMatchKey is (U32 | KnownMatchTag)

trait val KnownMatchJob
  fun run(b: KnownBox box): U64

primitive KnownMatchJob1 is KnownMatchJob
  fun run(b: KnownBox box): U64 => b.n + 1

primitive KnownMatchJob2 is KnownMatchJob
  fun run(b: KnownBox box): U64 => b.n + 2

primitive KnownMatchJob3 is KnownMatchJob
  fun run(b: KnownBox box): U64 => b.n + 3

primitive KnownMatchJob4 is KnownMatchJob
  fun run(b: KnownBox box): U64 => b.n + 4

primitive KnownMatchJob5 is KnownMatchJob
  fun run(b: KnownBox box): U64 => KnownBox(b.n + 5).n

primitive KnownMatch
  fun \noalloc\ apply(k: KnownMatchKey, b: KnownBox box): U64 => _run(k, b)

  fun _run(k: KnownMatchKey, b: KnownBox box): U64 =>
    let j: KnownMatchJob =
      match \exhaustive\ k
      | let u: U32 => KnownMatchJob2
      | let t: KnownMatchTag => KnownMatchJob1
      end
    j.run(b)

// KnownReadTwo has to call an unknown method, so HeapToStack can't inspect it
// in another package. It then can't show there that KnownReadTwo doesn't keep
// the new box of KnownReadStart. So KnownReadStart must not be inlined.
primitive KnownReadTwo
  fun \noalloc, noinline\ apply(a: KnownBox box, j: KnownJob, b: KnownBox box)
    : U64
  =>
    a.n + KnownRun(j, b)

primitive KnownReadStart
  fun \noalloc\ apply(k: KnownMatchKey, b: KnownBox box): U64 => _run(k, b)

  fun _run(k: KnownMatchKey, b: KnownBox box): U64 =>
    let j: KnownHeldJob =
      match \exhaustive\ k
      | let u: U32 => KnownHeldJob2
      | let t: KnownMatchTag => KnownHeldJob1
      end
    j.run(b) + KnownReadTwo(KnownBox(b.n), KnownJob1, b)

// If all is false, the caller of KnownReadSome gets no new box.
primitive KnownReadSome
  fun \noalloc\ apply(all: Bool, j: KnownHeldJob, b: KnownBox box): U64 =>
    _run(all, j, b)

  fun _run(all: Bool, j: KnownHeldJob, b: KnownBox box): U64 =>
    let n = j.run(b)
    if all then n + KnownReadTwo(KnownBox(b.n), KnownJob1, b) else n end

trait val KnownOuter
  fun go(b: KnownBox box): U64

primitive KnownOuterTuple is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownTuple((KnownJob1, b))

primitive KnownOuterNestedTuple is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownNestedTuple(((KnownJob2, b), 100))

primitive KnownOuterNestedTupleLocal is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    let t = ((KnownJob2, b), U64(100))
    KnownNestedTuple(t)

primitive KnownOuterTupleTwoStep is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownTupleTwoStep((KnownTupleStep1, KnownJob3, b))

primitive KnownOuterTaggedObject is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownTagged(KnownNumber1, KnownHeldJob4, b)

primitive KnownOuterTaggedNumber is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownTagged(U32(200), KnownHeldJob1, b)

primitive KnownOuterTwoStep is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownTwoStep(KnownStep1, KnownLeaf2, b)

primitive KnownOuterHelperTwoStep is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownHelperTwoStep(KnownHelperStep1, KnownHelperLeaf3, b)

primitive KnownOuterNoallocTwoStep is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownNoallocTwoStep(KnownNoallocStep1, KnownLeaf4, b, 7)

primitive KnownOuterMatch is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 => KnownMatch(KnownMatchTag, b)

primitive KnownOuterReadSome is KnownOuter
  fun \noinline\ go(b: KnownBox box): U64 =>
    KnownReadSome(false, KnownHeldJob1, b)

primitive KnownOuterAllocates is KnownOuter
  fun go(b: KnownBox box): U64 => KnownBox(b.n + 5).n
