class \nodoc\ _Inner
  var array: Array[U64]

  new create(array': Array[U64]) =>
    array = array'

class \nodoc\ _Outer
  var inner: _Inner
  embed held: _Inner

  new create(length: USize) =>
    inner = _Inner(Array[U64].init(0, length))
    held = _Inner(Array[U64].init(7, length))

actor \nodoc\ _NestedStackObjects
  // The array length is read from a field so that the optimizer can't treat it
  // as a constant or move the arrays to the stack.
  var _length: USize = 64
  var _last: Array[U64] = Array[U64]

  new create() =>
    _run()

  // In an optimized build the outer object and its inner object are on the
  // stack. Only `outer.inner` refers to one array, and only `outer.held` refers
  // to the other. The pony_triggergc call in the first iteration makes the poll
  // on the second iteration collect. If that collection did not trace one of
  // the arrays, it would free that array, and the arrays allocated after the
  // collection could reuse the freed array's header and change its values.
  // test/libponyc/codegen_optimisation.cc compiles this file and looks up the
  // names _NestedStackObjects, _run, _Outer and _Inner.
  // cmake/RunMidbehaviorGC.cmake looks up _NestedStackObjects and _run in the
  // trace.
  be _run() =>
    let outer = _Outer(_length)
    var i: USize = 0
    while i < 4 do
      var k: USize = 0
      while k < 8 do
        _last = Array[U64].init(9, _length)
        k = k + 1
      end
      try
        if outer.inner.array(_length - 1)? != i.u64() then
          @pony_exitcode(64)
        end
        if outer.held.array(_length - 1)? != 7 then @pony_exitcode(65) end
      else
        @pony_exitcode(66)
      end
      outer.inner.array = Array[U64].init((i + 1).u64(), _length)
      if i == 0 then @pony_triggergc(@pony_ctx()) end
      i = i + 1
    end
