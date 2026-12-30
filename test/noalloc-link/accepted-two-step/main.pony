use "lib"

// The methods that Calls uses are in another package, so ThinLTO has to import
// them.
primitive Calls
  fun \noalloc\ step(): U64 => _go(OuterStep, Box(10))

  fun \noalloc\ noalloc_step(): U64 => _go(OuterNoallocStep, Box(10))

  fun _go(o: Outer, b: Box box): U64 => o.go(b)

  fun sum_all(): U64 =>
    """
    Calls every implementer, so that no call has only one possible target.
    """
    let b = Box(1)
    var sum: U64 = 0
    for l in [as Leaf: Leaf1; Leaf2; Leaf3; Leaf4; Leaf5].values() do
      for s in [as Step: Step1; Step2; Step3; Step4; Step5].values() do
        sum = sum + StepStart(s, l, b)
      end
      for s in
        [as NoallocStep:
          NoallocStep1; NoallocStep2; NoallocStep3; NoallocStep4; NoallocStep5
        ].values()
      do
        sum = sum + NoallocStepStart(s, l, b)
      end
    end
    for j in [as Job: Job1; Job2; Job3; Job4; Job5].values() do
      sum = sum + RunJob(j, b)
    end
    for o in
      [as Outer: OuterStep; OuterNoallocStep; Outer3; Outer4; Outer5].values()
    do
      sum = sum + o.go(b)
    end
    sum

actor Main
  new create(env: Env) =>
    env.out.print("step " + Calls.step().string())
    env.out.print("noalloc_step " + Calls.noalloc_step().string())
    env.out.print("sum " + Calls.sum_all().string())
