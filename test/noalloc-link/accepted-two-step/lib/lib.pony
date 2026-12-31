class Box
  let n: U64

  new create(n': U64) =>
    n = n'

trait val Job
  fun run(b: Box box): U64

primitive Job1 is Job
  fun run(b: Box box): U64 => b.n + 10

primitive Job2 is Job
  fun run(b: Box box): U64 => b.n + 20

primitive Job3 is Job
  fun run(b: Box box): U64 => b.n + 30

primitive Job4 is Job
  fun run(b: Box box): U64 => b.n + 40

primitive Job5 is Job
  fun run(b: Box box): U64 => Box(b.n + 50).n

primitive RunJob
  fun \noalloc\ apply(j: Job, b: Box box): U64 => _run(j, b)

  fun _run(j: Job, b: Box box): U64 => j.run(b)

trait val Leaf
  fun \noalloc\ leaf(b: Box box): U64

primitive Leaf1 is Leaf
  fun \noalloc\ leaf(b: Box box): U64 => b.n + 1

primitive Leaf2 is Leaf
  fun \noalloc\ leaf(b: Box box): U64 => b.n + 2

primitive Leaf3 is Leaf
  fun \noalloc\ leaf(b: Box box): U64 => b.n + 3

primitive Leaf4 is Leaf
  fun \noalloc\ leaf(b: Box box): U64 => b.n + 4

primitive Leaf5 is Leaf
  fun \noalloc\ leaf(b: Box box): U64 => b.n + 5

trait val Step
  fun step(l: Leaf, b: Box box): U64

primitive Step1 is Step
  fun step(l: Leaf, b: Box box): U64 => l.leaf(b)

primitive Step2 is Step
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job2, Box(b.n + 2))

primitive Step3 is Step
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job3, Box(b.n + 3))

primitive Step4 is Step
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job4, Box(b.n + 4))

primitive Step5 is Step
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job5, Box(b.n + 5))

primitive StepStart
  fun \noalloc\ apply(s: Step, l: Leaf, b: Box box): U64 => _run(s, l, b)

  fun _run(s: Step, l: Leaf, b: Box box): U64 => s.step(l, b)

// Like Step, but NoallocStep1.step is \noalloc\ itself.
trait val NoallocStep
  fun step(l: Leaf, b: Box box): U64

primitive NoallocStep1 is NoallocStep
  fun \noalloc\ step(l: Leaf, b: Box box): U64 => l.leaf(b)

primitive NoallocStep2 is NoallocStep
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job2, Box(b.n + 2))

primitive NoallocStep3 is NoallocStep
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job3, Box(b.n + 3))

primitive NoallocStep4 is NoallocStep
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job4, Box(b.n + 4))

primitive NoallocStep5 is NoallocStep
  fun step(l: Leaf, b: Box box): U64 => RunJob(Job5, Box(b.n + 5))

primitive NoallocStepStart
  fun \noalloc\ apply(s: NoallocStep, l: Leaf, b: Box box): U64 =>
    _run(s, l, b)

  fun _run(s: NoallocStep, l: Leaf, b: Box box): U64 => s.step(l, b)

trait val Outer
  fun go(b: Box box): U64

primitive OuterStep is Outer
  fun \noinline\ go(b: Box box): U64 => StepStart(Step1, Leaf1, b)

primitive OuterNoallocStep is Outer
  fun \noinline\ go(b: Box box): U64 =>
    NoallocStepStart(NoallocStep1, Leaf2, b)

primitive Outer3 is Outer
  fun go(b: Box box): U64 => b.n + 3

primitive Outer4 is Outer
  fun go(b: Box box): U64 => b.n + 4

primitive Outer5 is Outer
  fun go(b: Box box): U64 => Box(b.n + 5).n
