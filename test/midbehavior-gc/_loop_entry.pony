actor \nodoc\ _LoopEntry
  // The array length and the step count are read from fields so that the
  // optimizer can't treat them as constants, move the arrays to the stack, or
  // remove the loop.
  var _length: USize = 64
  var _steps: USize = 3
  var _chain: (_Link | None) = None
  var _held: Array[U64] = Array[U64]
  var _reached: (_Link | None) = None

  new create() =>
    let fourth = _Link(4, _length, None)
    let third = _Link(3, _length, fourth)
    let second = _Link(2, _length, third)
    _chain = _Link(1, _length, second)
    _run()

  // cur is the loop's only reference to the chain, and on entry to the loop it
  // holds the first link. The array allocated and dropped before the
  // pony_triggergc call is garbage for the collection to free. The
  // pony_triggergc call makes the next poll collect, and the loop's poll is the
  // only poll after it in this behavior. Nothing in the loop can allocate. In
  // an optimized build with a ponyc from the release preset, the loop can have
  // a copy without its poll, which runs on an entry on which no collection is
  // due. This entry must run the loop with its poll.
  // test/libponyc/codegen_optimisation.cc compiles this file and looks up the
  // names _LoopEntry and _run. cmake/RunMidbehaviorGC.cmake looks up _LoopEntry
  // and _run in the trace.
  be _run() =>
    var cur =
      match _chain = None
      | let link: _Link => link
      else
        @pony_exitcode(46)
        return
      end
    let held = Array[U64].init(7, _length)
    Array[U64].init(8, _length)
    @pony_triggergc(@pony_ctx())
    var i: USize = 0
    while i < _steps do
      cur = cur.next_or_self()
      i = i + 1
    end
    _held = held
    _reached = cur
    _check()

  // If the collection in _run freed held or the chain, these allocations could
  // reuse that storage and overwrite the values checked below.
  be _check() =>
    var i: U64 = 0
    while i < 8 do
      _Link(100 + i, _length, None)
      i = i + 1
    end
    try
      if _held(_length - 1)? != 7 then @pony_exitcode(47) end
      match _reached
      | let link: _Link =>
        if (link.value != 4) or (link.payload(_length - 1)? != 4) then
          @pony_exitcode(48)
        end
      else
        @pony_exitcode(49)
      end
    else
      @pony_exitcode(50)
    end
