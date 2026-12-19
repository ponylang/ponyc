actor \nodoc\ _EmptyArrayClone
  embed _scratch: _Scratch = _Scratch
  var _kept: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // An array that has never allocated has a null pointer. The clone is also
  // an array that has never allocated, so the copy has a null destination and
  // zero elements.
  be _run() =>
    _kept = Array[_Leaf].clone()
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(100) end
    if _kept.size() != 0 then @pony_exitcode(101) end
