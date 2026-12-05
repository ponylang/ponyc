actor \nodoc\ _AllocatingLoopEntry
  // The array length and the step count are read from fields so that the
  // optimizer can't treat them as constants or remove the loop.
  var _length: USize = 64
  var _steps: USize = 1000
  var _last: Array[U64] = Array[U64]

  new create() =>
    _run()
    _run()

  // Each iteration of the loop allocates an array and drops the array of the
  // iteration before, so the actor's heap grows past its next collection
  // threshold during the loop. The behavior doesn't call pony_triggergc, so no
  // collection is due on entry to the loop. This mode checks that the loop's
  // poll collects. The second run checks this again after a collection has set
  // a new threshold. cmake/RunMidbehaviorGC.cmake looks up _AllocatingLoopEntry
  // and _run in the trace.
  be _run() =>
    var i: USize = 0
    while i < _steps do
      _last = Array[U64].init(i.u64(), _length)
      i = i + 1
    end
