actor \nodoc\ _RootlessLoopEntry
  // The array length and the step count are read from fields so that the
  // optimizer can't treat them as constants or remove the loop.
  var _length: USize = 64
  var _steps: USize = 3
  var _sum: U64 = 0

  new create() =>
    _run()

  // The array allocated and dropped before the pony_triggergc call is garbage
  // for the collection to free. The pony_triggergc call makes the next poll
  // collect, and the loop's poll is the only poll after it in this behavior.
  // The loop works on numbers only, so no reference is live across its poll,
  // and nothing in it can allocate. In an optimized build with a ponyc from the
  // release preset, the loop can have a copy without its poll, which runs on an
  // entry on which no collection is due. This entry must run the loop with its
  // poll. test/libponyc/codegen_optimisation.cc compiles this file and looks up
  // the names _RootlessLoopEntry and _run. cmake/RunMidbehaviorGC.cmake looks
  // up _RootlessLoopEntry and _run in the trace.
  be _run() =>
    Array[U64].init(8, _length)
    @pony_triggergc(@pony_ctx())
    var s: U64 = 0
    var i: USize = 0
    while i < _steps do
      s = s + (i.u64() xor (s >> 3))
      i = i + 1
    end
    _sum = s
