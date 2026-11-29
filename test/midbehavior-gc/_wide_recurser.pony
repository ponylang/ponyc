actor \nodoc\ _WideRecurser
  // The held arrays' length is read from a field so that the optimizer can't
  // treat it as a constant and move the arrays to the stack, which would
  // leave no heap array held across the collection.
  var _length: USize = 64

  new create() => _run()

  be _run() =>
    _descend(8, 1, 2, 3)

  // This method and _descend in WideRecursionCallRequestsANativeFrameMap in
  // test/libponyc/codegen_optimisation.cc must take the same parameters.
  // Whether the recursive call can use a native frame map depends on the
  // collecting copy's parameter count: here six (receiver, depth, a, b, c,
  // parent frame), which is within the limit of native_signature in
  // src/libponyc/codegen/gengc.c. Change both together.
  //
  // held stays live across the recursive call while a collection runs. The
  // check after the recursive call compares the value stored in held, so it
  // fails if the collection freed held and its storage was reused and
  // overwritten.
  fun \noinline\ _descend(depth: U64, a: U64, b: U64, c: U64) =>
    let held = Array[U64].init(depth + a + b + c, _length)
    if depth == 4 then @pony_triggergc(@pony_ctx()) end
    if depth > 0 then _descend(depth - 1, a, b, c) end
    try
      if held(_length - 1)? != (depth + a + b + c) then @pony_exitcode(44) end
    else
      @pony_exitcode(45)
    end
