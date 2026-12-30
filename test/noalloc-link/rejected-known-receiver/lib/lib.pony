class Object
  var n: U64

  new create(n': U64) =>
    n = n'

class Kept
  var object': (Object | None) = None

  new create() =>
    None

// Capture1 keeps the object, so the caller has to allocate it on the heap.
trait val Capture
  fun run(k: Kept, o: Object): U64

primitive Capture1 is Capture
  fun run(k: Kept, o: Object): U64 =>
    k.object' = o
    o.n + 1

primitive Capture2 is Capture
  fun run(k: Kept, o: Object): U64 => o.n + 2

primitive Capture3 is Capture
  fun run(k: Kept, o: Object): U64 => o.n + 3

primitive Capture4 is Capture
  fun run(k: Kept, o: Object): U64 => o.n + 4

primitive Capture5 is Capture
  fun run(k: Kept, o: Object): U64 => Object(o.n + 5).n

primitive TupleStart
  fun \noalloc\ apply(t: (Capture, Kept, Object)): U64 => _run(t)

  fun _run(t: (Capture, Kept, Object)): U64 => t._1.run(t._2, t._3)

interface val Digit
  fun u64(): U64

primitive Digit1
  fun u64(): U64 => 1

primitive Digit2
  fun u64(): U64 => 2

primitive Digit3
  fun u64(): U64 => 3

primitive Digit4
  fun u64(): U64 => 4

primitive Digit5
  fun u64(): U64 => Object(5).n

primitive TaggedStart
  fun \noalloc\ apply(t: Digit, c: Capture, k: Kept, o: Object): U64 =>
    _run(t, c, k, o)

  fun _run(t: Digit, c: Capture, k: Kept, o: Object): U64 =>
    t.u64() + c.run(k, o)

trait val Step
  fun step(c: Capture, k: Kept, o: Object): U64

primitive Step1 is Step
  fun step(c: Capture, k: Kept, o: Object): U64 => c.run(k, o)

primitive Step2 is Step
  fun step(c: Capture, k: Kept, o: Object): U64 => o.n + 2

primitive Step3 is Step
  fun step(c: Capture, k: Kept, o: Object): U64 => o.n + 3

primitive Step4 is Step
  fun step(c: Capture, k: Kept, o: Object): U64 => o.n + 4

primitive Step5 is Step
  fun step(c: Capture, k: Kept, o: Object): U64 => Object(o.n + 5).n

primitive TwoStepStart
  fun \noalloc\ apply(s: Step, c: Capture, k: Kept, o: Object): U64 =>
    _run(s, c, k, o)

  fun _run(s: Step, c: Capture, k: Kept, o: Object): U64 => s.step(c, k, o)

// Like Step, but NoallocStep1.step is \noalloc\ and calls a \noalloc\ helper.
trait val NoallocStep
  fun step(c: Capture, k: Kept, o: Object, n: U16): U64

primitive NoallocHelper
  fun \noalloc\ apply(c: Capture, k: Kept, o: Object): U64 => _run(c, k, o)

  fun _run(c: Capture, k: Kept, o: Object): U64 => c.run(k, o)

primitive NoallocStep1 is NoallocStep
  fun \noalloc\ step(c: Capture, k: Kept, o: Object, n: U16): U64 =>
    NoallocHelper(c, k, o) + n.u64()

primitive NoallocStep2 is NoallocStep
  fun step(c: Capture, k: Kept, o: Object, n: U16): U64 => o.n + 2

primitive NoallocStep3 is NoallocStep
  fun step(c: Capture, k: Kept, o: Object, n: U16): U64 => o.n + 3

primitive NoallocStep4 is NoallocStep
  fun step(c: Capture, k: Kept, o: Object, n: U16): U64 => o.n + 4

primitive NoallocStep5 is NoallocStep
  fun step(c: Capture, k: Kept, o: Object, n: U16): U64 => Object(o.n + 5).n

primitive NoallocStepStart
  fun \noalloc\ apply(s: NoallocStep, c: Capture, k: Kept, o: Object): U64 =>
    _run(s, c, k, o)

  fun _run(s: NoallocStep, c: Capture, k: Kept, o: Object): U64 =>
    s.step(c, k, o, 7)

primitive Tag

primitive MatchStart
  fun \noalloc\ apply(t: (U32 | Tag), k: Kept, o: Object): U64 =>
    _run(t, k, o)

  fun _run(t: (U32 | Tag), k: Kept, o: Object): U64 =>
    let c: Capture =
      match \exhaustive\ t
      | let u: U32 => Capture2
      | let t': Tag => Capture1
      end
    c.run(k, o)

trait val Outer
  fun go(k: Kept, o: Object): U64

primitive OuterTuple is Outer
  fun \noinline\ go(k: Kept, o: Object): U64 => TupleStart((Capture1, k, o))

primitive OuterTagged is Outer
  fun \noinline\ go(k: Kept, o: Object): U64 =>
    TaggedStart(Digit1, Capture1, k, o)

primitive OuterTwoStep is Outer
  fun \noinline\ go(k: Kept, o: Object): U64 =>
    TwoStepStart(Step1, Capture1, k, o)

primitive OuterNoallocStep is Outer
  fun \noinline\ go(k: Kept, o: Object): U64 =>
    NoallocStepStart(NoallocStep1, Capture1, k, o)

primitive OuterMatch is Outer
  fun \noinline\ go(k: Kept, o: Object): U64 => MatchStart(Tag, k, o)

primitive OuterAllocates is Outer
  fun go(k: Kept, o: Object): U64 => Object(o.n + 5).n
