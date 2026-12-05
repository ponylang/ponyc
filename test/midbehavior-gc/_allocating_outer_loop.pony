actor \nodoc\ _AllocatingOuterLoop
  // The array length and the step count are read from fields so that the
  // optimizer can't treat them as constants, move the arrays to the stack, or
  // remove the loops.
  var _length: USize = 64
  var _steps: USize = 2
  var _chain: (_Link | None) = None
  var _held: Array[U64] = Array[U64]
  var _reached: (_Link | None) = None
  var _last: Array[U64] = Array[U64]

  new create() =>
    let fourth = _Link(4, _length, None)
    let third = _Link(3, _length, fourth)
    let second = _Link(2, _length, third)
    _chain = _Link(1, _length, second)
    _run()

  // An inner loop steps cur through the chain inside an outer loop. The outer
  // loop allocates, and nothing in the inner loop can. The pony_triggergc call
  // in the last iteration of the outer loop makes the next poll collect: the
  // inner loop's poll, the only poll after it in this behavior, where cur is
  // the behavior's only reference to the chain. In an optimized build with a
  // ponyc from the release preset, the inner loop can have a copy without its
  // poll. On each entry to the inner loop, the heap test selects the inner loop
  // or its copy. The last entry must run the inner loop with its poll.
  // test/libponyc/codegen_optimisation.cc compiles this file and looks up the
  // names _AllocatingOuterLoop and _run. cmake/RunMidbehaviorGC.cmake looks up
  // _AllocatingOuterLoop and _run in the trace.
  be _run() =>
    var cur =
      match _chain = None
      | let link: _Link => link
      else
        @pony_exitcode(56)
        return
      end
    let held = Array[U64].init(7, _length)
    var i: USize = 0
    while i < _steps do
      _last = Array[U64].init(8, _length)
      if i == (_steps - 1) then @pony_triggergc(@pony_ctx()) end
      var j: USize = 0
      while j < _steps do
        cur = cur.next_or_self()
        j = j + 1
      end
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
      if _held(_length - 1)? != 7 then @pony_exitcode(57) end
      match _reached
      | let link: _Link =>
        if (link.value != 4) or (link.payload(_length - 1)? != 4) then
          @pony_exitcode(58)
        end
      else
        @pony_exitcode(59)
      end
    else
      @pony_exitcode(60)
    end
