use "lib"

primitive Caller
  fun \noalloc\ held_alloc(n: U64): U64 =>
    _det_alloc(DetAlloc5, n)

  fun \noalloc\ det_noinline_alloc(n: U64): U64 =>
    _det_alloc(DetNoInlineAlloc, n)

  fun _det_alloc(j: DetAllocJob, n: U64): U64 =>
    DetAllocStart(j, Object(n))

  fun \noalloc\ tuple_capture(k: Kept, n: U64): U64 =>
    CaptureTuple.take(k, (Object(n), 3))

  fun \noalloc\ virt_noalloc_capture(k: Kept, n: U64): U64 =>
    _virt_capture(CaptureVirt5, k, n)

  fun _virt_capture(op: CaptureVirtOp, k: Kept, n: U64): U64 =>
    op.run(k, Object(n))

  fun \noalloc\ bare_alloc(n: U64): U64 =>
    _bare_alloc(BareAlloc5, n)

  fun _bare_alloc(b: BareAlloc, n: U64): U64 =>
    b.run(Object(n))

  fun \noalloc\ bare_noinline_capture(k: Kept, n: U64): U64 =>
    CaptureBare.take(k, Object(n))

  fun \noalloc\ dyn_outer_noinline(m: Nested, n: U64): U64 =>
    _dyn_outer(DynOuter1, m, n)

  fun _dyn_outer(d: DynOuter, m: Nested, n: U64): U64 =>
    d.job(m, Object(n))

  fun \noalloc\ cap_outer_noinline(k: Kept, n: U64): U64 =>
    _cap_outer(CapOuter1, k, n)

  fun _cap_outer(c: CapOuter, k: Kept, n: U64): U64 =>
    c.job(k, Object(n))

actor Main
  new create(env: Env) =>
    let n = env.args.size().u64()
    let kept = Kept
    for m in [as Nested: Nested1; Nested2; Nested3; Nested4; Nested5].values()
    do
      env.out.print(Nest(m, Object(n)).string())
    end
    for j in
      [as DetAllocJob:
        DetAlloc1; DetAlloc2; DetAlloc3; DetAlloc4
        DetAlloc5; DetNoInlineAlloc].values()
    do
      env.out.print(DetAllocStart(j, Object(n)).string())
    end
    env.out.print(Caller.held_alloc(n).string())
    env.out.print(Caller.det_noinline_alloc(n).string())
    env.out.print(Caller.tuple_capture(kept, n).string())
    for op in
      [as CaptureVirtOp:
        CaptureVirt1; CaptureVirt2; CaptureVirt3
        CaptureVirt4; CaptureVirt5].values()
    do
      env.out.print(op.run(kept, Object(n)).string())
    end
    env.out.print(Caller.virt_noalloc_capture(kept, n).string())
    for b in
      [as BareAlloc:
        BareAlloc1; BareAlloc2; BareAlloc3; BareAlloc4; BareAlloc5].values()
    do
      env.out.print(b.run(Object(n)).string())
    end
    env.out.print(Caller.bare_alloc(n).string())
    env.out.print(Caller.bare_noinline_capture(kept, n).string())
    for d in
      [as DynOuter: DynOuter1; DynOuter2; DynOuter3; DynOuter4; DynOuter5]
        .values()
    do
      env.out.print(d.job(Nested1, Object(n)).string())
    end
    env.out.print(Caller.dyn_outer_noinline(Nested1, n).string())
    for m in
      [as NestedCap:
        NestedCap1; NestedCap2; NestedCap3; NestedCap4; NestedCap5].values()
    do
      env.out.print(NestCap(m, kept, Object(n)).string())
    end
    for c in
      [as CapOuter: CapOuter1; CapOuter2; CapOuter3; CapOuter4; CapOuter5]
        .values()
    do
      env.out.print(c.job(kept, Object(n)).string())
    end
    env.out.print(Caller.cap_outer_noinline(kept, n).string())
