actor \nodoc\ _UnionResult
  new create() =>
    _recursive(1000)
    _never_polls(1000)

  be _recursive(n: USize) =>
    _UnionCheck(_count(n, "abc", 0), n + 3, 50)

  be _never_polls(n: USize) =>
    _UnionCheck(_UnionWalker.never_polls(n, "abc", 1), (3 * n) + 1, 51)

  fun _count(n: USize, s: String, acc: USize): (USize | None) =>
    if n == 0 then acc + s.size() else _count(n - 1, s, acc + 1) end

primitive \nodoc\ _UnionCheck
  fun apply(result: (USize | None), expected: USize, code: I32) =>
    try
      if (result as USize) != expected then @pony_exitcode(code) end
    else
      @pony_exitcode(code)
    end

class \nodoc\ _UnionWalker
  // Keep never_polls out-of-line so its collecting copy isn't inlined away.
  fun \noinline\ never_polls(n: USize, s: String, k: USize): (USize | None) =>
    var i = n
    var t = k
    // Codegen emits a collecting copy that never polls and doesn't use its
    // parent parameter, because the collector can't trace the Pointer[None],
    // which the method reads after the loop. OptimizeGcCalls redirects calls to
    // that copy to the ordinary method under optimization, so the copy runs
    // only in debug builds. UnionResultFixtureCopyNeverPolls in
    // test/libponyc/codegen_optimisation.cc has the same shape, using U64
    // for USize and a constant for s.size(). Change both together.
    let p = Pointer[None]
    while i > 0 do
      t = t + s.size()
      i = i - 1
    end
    if (t == 0) and p.is_null() then None else t end
