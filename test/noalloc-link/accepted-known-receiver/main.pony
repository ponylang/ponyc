use "lib"

// The methods that Calls uses are in another package, so ThinLTO has to import
// them.
primitive Calls
  fun \noalloc\ tuple(): U64 => _go(KnownOuterTuple, KnownBox(10))

  fun \noalloc\ nested_tuple(): U64 => _go(KnownOuterNestedTuple, KnownBox(10))

  fun \noalloc\ nested_tuple_local(): U64 =>
    _go(KnownOuterNestedTupleLocal, KnownBox(10))

  fun \noalloc\ tuple_two_step(): U64 =>
    _go(KnownOuterTupleTwoStep, KnownBox(10))

  fun \noalloc\ tagged_object(): U64 =>
    _go(KnownOuterTaggedObject, KnownBox(10))

  fun \noalloc\ tagged_number(): U64 =>
    _go(KnownOuterTaggedNumber, KnownBox(10))

  fun \noalloc\ two_step(): U64 => _go(KnownOuterTwoStep, KnownBox(10))

  fun \noalloc\ helper_two_step(): U64 =>
    _go(KnownOuterHelperTwoStep, KnownBox(10))

  fun \noalloc\ noalloc_two_step(): U64 =>
    _go(KnownOuterNoallocTwoStep, KnownBox(10))

  fun \noalloc\ match_union(): U64 => _go(KnownOuterMatch, KnownBox(10))

  fun \noalloc\ read_some(): U64 => _go(KnownOuterReadSome, KnownBox(10))

  fun \noalloc\ match_local(): U64 =>
    let k: KnownMatchKey = KnownMatchTag
    let j: KnownMatchJob =
      match \exhaustive\ k
      | let u: U32 => KnownMatchJob2
      | let t: KnownMatchTag => KnownMatchJob1
      end
    _run_job(j, KnownBox(10))

  fun \noalloc, noinline\ read(b: KnownBox box): U64 =>
    KnownReadStart(KnownMatchTag, b)

  fun _run_job(j: KnownMatchJob, b: KnownBox box): U64 => j.run(b)

  fun _go(o: KnownOuter, b: KnownBox box): U64 => o.go(b)

  fun sum_all(): U64 =>
    """
    Calls every implementer, so that no call has only one possible target.
    """
    let b = KnownBox(1)
    var sum: U64 = 0
    let jobs =
      [as KnownJob: KnownJob1; KnownJob2; KnownJob3; KnownJob4; KnownJob5]
    let leaves =
      [as KnownLeaf: KnownLeaf1; KnownLeaf2; KnownLeaf3; KnownLeaf4; KnownLeaf5]
    for j in jobs.values() do
      sum = sum + KnownRun(j, b) + KnownTuple((j, b))
      sum = sum + KnownNestedTuple(((j, b), 1))
      for s in
        [as KnownTupleStep:
          KnownTupleStep1; KnownTupleStep2; KnownTupleStep3
          KnownTupleStep4; KnownTupleStep5].values()
      do
        sum = sum + KnownTupleTwoStep((s, j, b))
      end
    end
    for j in
      [as KnownHeldJob:
        KnownHeldJob1; KnownHeldJob2; KnownHeldJob3
        KnownHeldJob4; KnownHeldJob5].values()
    do
      for t in
        [as KnownNumber:
          U8(1); I16(2); U32(3); F32(4)
          KnownNumber1; KnownNumber2; KnownNumber3
          KnownNumber4; KnownNumber5].values()
      do
        sum = sum + KnownTagged(t, j, b)
      end
      sum = sum + KnownReadSome(true, j, b) + KnownReadSome(false, j, b)
    end
    for l in leaves.values() do
      for s in
        [as KnownStep:
          KnownStep1; KnownStep2; KnownStep3; KnownStep4; KnownStep5].values()
      do
        sum = sum + KnownTwoStep(s, l, b)
      end
      for s in
        [as KnownNoallocStep:
          KnownNoallocStep1; KnownNoallocStep2; KnownNoallocStep3
          KnownNoallocStep4; KnownNoallocStep5].values()
      do
        sum = sum + KnownNoallocTwoStep(s, l, b, 7)
      end
    end
    for l in
      [as KnownHelperLeaf:
        KnownHelperLeaf1; KnownHelperLeaf2; KnownHelperLeaf3
        KnownHelperLeaf4; KnownHelperLeaf5].values()
    do
      for s in
        [as KnownHelperStep:
          KnownHelperStep1; KnownHelperStep2; KnownHelperStep3
          KnownHelperStep4; KnownHelperStep5].values()
      do
        sum = sum + KnownHelperTwoStep(s, l, b)
      end
    end
    for j in jobs.values() do
      sum = sum + KnownReadTwo(b, j, b)
    end
    for k in [as KnownMatchKey: U32(1); KnownMatchTag].values() do
      sum = sum + KnownMatch(k, b) + KnownReadStart(k, b)
    end
    for j in
      [as KnownMatchJob:
        KnownMatchJob1; KnownMatchJob2; KnownMatchJob3
        KnownMatchJob4; KnownMatchJob5].values()
    do
      sum = sum + j.run(b)
    end
    for o in
      [as KnownOuter:
        KnownOuterTuple
        KnownOuterNestedTuple
        KnownOuterNestedTupleLocal
        KnownOuterTupleTwoStep
        KnownOuterTaggedObject
        KnownOuterTaggedNumber
        KnownOuterTwoStep
        KnownOuterHelperTwoStep
        KnownOuterNoallocTwoStep
        KnownOuterMatch
        KnownOuterReadSome
        KnownOuterAllocates].values()
    do
      sum = sum + o.go(b)
    end
    sum

actor Main
  new create(env: Env) =>
    env.out.print("tuple " + Calls.tuple().string())
    env.out.print("nested_tuple " + Calls.nested_tuple().string())
    env.out.print(
      "nested_tuple_local " + Calls.nested_tuple_local().string())
    env.out.print("tuple_two_step " + Calls.tuple_two_step().string())
    env.out.print("tagged_object " + Calls.tagged_object().string())
    env.out.print("tagged_number " + Calls.tagged_number().string())
    env.out.print("two_step " + Calls.two_step().string())
    env.out.print("helper_two_step " + Calls.helper_two_step().string())
    env.out.print("noalloc_two_step " + Calls.noalloc_two_step().string())
    env.out.print("match_union " + Calls.match_union().string())
    env.out.print("match_local " + Calls.match_local().string())
    env.out.print("read " + Calls.read(KnownBox(10)).string())
    env.out.print("read_some " + Calls.read_some().string())
    env.out.print("sum " + Calls.sum_all().string())
