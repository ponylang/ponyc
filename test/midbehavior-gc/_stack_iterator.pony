actor \nodoc\ _StackIterator
  // The array length and the value are read from fields so that the optimizer
  // can't treat them as constants, move the arrays to the stack, or remove the
  // loop.
  var _length: USize = 64
  var _value: U64 = 3
  var _last: Array[U64] = Array[U64]

  new create() =>
    _run()

  // Only the loop's iterator refers to the array that the loop steps through,
  // and in an optimized build the iterator is on the stack. The loop allocates,
  // so it polls on each iteration. The pony_triggergc call in the first
  // iteration makes the poll on the second iteration collect. If that
  // collection freed the array, the arrays allocated after the collection
  // could reuse the freed array's header and change the values that the loop
  // adds.
  // test/libponyc/codegen_optimisation.cc compiles this file and looks up the
  // names _StackIterator and _run. cmake/RunMidbehaviorGC.cmake looks up
  // _StackIterator and _run in the trace.
  be _run() =>
    var sum: U64 = 0
    var i: USize = 0
    for x in Array[U64].init(_value, _length).values() do
      _last = Array[U64].init(9, _length)
      if i == 0 then @pony_triggergc(@pony_ctx()) end
      sum = sum + x
      i = i + 1
    end
    if (i != _length) or (sum != (_value * _length.u64())) then
      @pony_exitcode(61)
    end
