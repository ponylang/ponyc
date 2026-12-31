use "lib"

primitive Caller
  fun \noalloc\ tuple(k: Kept, n: U64): U64 => _go(OuterTuple, k, Object(n))

  fun \noalloc\ tagged(k: Kept, n: U64): U64 => _go(OuterTagged, k, Object(n))

  fun \noalloc\ two_step(k: Kept, n: U64): U64 =>
    _go(OuterTwoStep, k, Object(n))

  fun \noalloc\ noalloc_step(k: Kept, n: U64): U64 =>
    _go(OuterNoallocStep, k, Object(n))

  fun \noalloc\ match_union(k: Kept, n: U64): U64 =>
    _go(OuterMatch, k, Object(n))

  fun _go(o: Outer, k: Kept, object': Object): U64 => o.go(k, object')

actor Main
  new create(env: Env) =>
    let n = env.args.size().u64()
    let k = Kept
    var sum = Caller.tuple(k, n) + Caller.tagged(k, n) + Caller.two_step(k, n)
      + Caller.noalloc_step(k, n) + Caller.match_union(k, n)
    for c in
      [as Capture: Capture1; Capture2; Capture3; Capture4; Capture5].values()
    do
      sum = sum + TupleStart((c, k, Object(n)))
      for t in
        [as Digit:
          U8(1); U32(3); Digit1; Digit2; Digit3; Digit4; Digit5].values()
      do
        sum = sum + TaggedStart(t, c, k, Object(n))
      end
      for s in [as Step: Step1; Step2; Step3; Step4; Step5].values() do
        sum = sum + TwoStepStart(s, c, k, Object(n))
      end
      for s in
        [as NoallocStep:
          NoallocStep1; NoallocStep2; NoallocStep3; NoallocStep4; NoallocStep5
        ].values()
      do
        sum = sum + NoallocStepStart(s, c, k, Object(n))
      end
    end
    for o in
      [as Outer:
        OuterTuple; OuterTagged; OuterTwoStep; OuterNoallocStep; OuterMatch
        OuterAllocates
      ].values()
    do
      sum = sum + o.go(k, Object(n))
    end
    sum = sum + MatchStart(U32(1), k, Object(n)) + MatchStart(Tag, k, Object(n))
    env.out.print(sum.string())
