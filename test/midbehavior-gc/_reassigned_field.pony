class \nodoc\ _Holder
  var array: Array[U64]

  new create(array': Array[U64]) =>
    array = array'

actor \nodoc\ _ReassignedField
  // The array length is read from a field so that the optimizer can't treat it
  // as a constant or move the arrays to the stack.
  var _length: USize = 64
  var _last: Array[U64] = Array[U64]

  new create() =>
    _run()

  // In an optimized build the holder is on the stack, and its field is the only
  // reference to the array that the previous iteration stored there. The
  // pony_triggergc call in the first iteration makes the poll on the second
  // iteration collect. If that collection traced an earlier value of the field,
  // it would free the current array, and the arrays allocated after the
  // collection could reuse the freed array's header and change its values.
  // test/libponyc/codegen_optimisation.cc compiles this file and looks up the
  // names _ReassignedField, _run and _Holder. cmake/RunMidbehaviorGC.cmake
  // looks up _ReassignedField and _run in the trace.
  be _run() =>
    let holder = _Holder(Array[U64].init(0, _length))
    var i: USize = 0
    while i < 4 do
      var k: USize = 0
      while k < 8 do
        _last = Array[U64].init(9, _length)
        k = k + 1
      end
      try
        if holder.array(_length - 1)? != i.u64() then @pony_exitcode(62) end
      else
        @pony_exitcode(63)
      end
      holder.array = Array[U64].init((i + 1).u64(), _length)
      if i == 0 then @pony_triggergc(@pony_ctx()) end
      i = i + 1
    end
