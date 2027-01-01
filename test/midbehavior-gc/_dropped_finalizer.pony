primitive \nodoc\ _DroppedFinalizer
  """
  Starts one actor for each case. Each actor gives up its last reference to an
  object with a finalizer, and then has to collect. In _DropsPointerHolder, the
  actor shares no object, and only the finalizer uses what the object refers
  to. In the other cases, a collection can't read the object's fields, because
  the actor has sent or received an object. In _SendsChild, another actor uses
  an object that the object with the finalizer referred to before. In the rest,
  something still uses an object that it refers to, or one that is embedded in
  it.
  """
  fun apply() =>
    _SendsParent
    _SendsChild
    _DropsReceived.receive(recover val _filled(3) end)
    _DropsOuter
    _DropsPointerHolder

  fun _filled(value: U64): Array[U64] =>
    Array[U64].init(value, 16)

  fun _check(data: Array[U64] box, value: U64) =>
    for found in data.values() do
      if found != value then @pony_exitcode(110) end
    end

class \nodoc\ _FinalizedParent
  let child: Array[U64]
  let _number: U64 = 1

  new iso create(value: U64) => child = _DroppedFinalizer._filled(value)

  fun _final() => _number

class \nodoc\ _FinalizedHolder
  var _child: Array[U64] iso
  let _number: U64 = 1

  new create(child: Array[U64] iso) => _child = consume child

  fun ref take(): Array[U64] iso^ => _child = recover Array[U64] end

  fun _final() => _number

class \nodoc\ _FinalizedReader
  let _child: Array[U64] val
  let _number: U64 = 1

  new create(child: Array[U64] val) => _child = child

  fun _final() => _number

class \nodoc\ _EmbeddedPart
  let data: Array[U64]

  new create(value: U64) => data = _DroppedFinalizer._filled(value)

class \nodoc\ _FinalizedOuter
  embed part: _EmbeddedPart
  let _number: U64 = 1

  new create(value: U64) => part = _EmbeddedPart(value)

  fun _final() => _number

class \nodoc\ _EmbeddedPointer
  // As large as the buffers of _Scratch. If a collection frees it, one of them
  // takes its memory.
  let _text: String ref = String((_ScratchLength() * 8) - 1)
  let pointer: Pointer[U8] tag

  new create() =>
    _text.append("kept")
    pointer = _text.cpointer()

class \nodoc\ _FinalizedPointerHolder
  embed _part: _EmbeddedPointer = _EmbeddedPointer

  new create() => None

  fun _final() =>
    if @memcmp(_part.pointer, "kept".cpointer(), 4) != 0 then
      @pony_exitcode(114)
    end
    @count_final()

actor \nodoc\ _DroppedFinalizerPeer
  """
  Keeps what it gets. A sender can ask for a check after it has collected.
  """
  var _parent: (_FinalizedParent | None) = None
  var _child: Array[U64] = Array[U64]

  be keep_parent(parent: _FinalizedParent iso) => _parent = consume parent

  be keep_child(child: Array[U64] iso) => _child = consume child

  be check_parent(value: U64) =>
    match \exhaustive\ _parent
    | let parent: _FinalizedParent =>
      _DroppedFinalizer._check(parent.child, value)
    | None => @pony_exitcode(111)
    end

  be check_child(value: U64) => _DroppedFinalizer._check(_child, value)

actor \nodoc\ _SendsParent
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    let peer = _DroppedFinalizerPeer
    peer.keep_parent(_FinalizedParent(1))
    if not _scratch.reuses_storage() then @pony_exitcode(112) end
    peer.check_parent(1)

actor \nodoc\ _SendsChild
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    let peer = _DroppedFinalizerPeer
    peer.keep_child(
      _FinalizedHolder(recover _DroppedFinalizer._filled(2) end).take())
    if not _scratch.reuses_storage() then @pony_exitcode(115) end
    peer.check_child(2)

actor \nodoc\ _DropsReceived
  embed _scratch: _Scratch = _Scratch

  be receive(data: Array[U64] val) =>
    _FinalizedReader(data)
    if not _scratch.reuses_storage() then @pony_exitcode(116) end
    _DroppedFinalizer._check(data, 3)

actor \nodoc\ _DropsOuter
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    _DroppedFinalizerPeer.keep_child(recover _DroppedFinalizer._filled(1) end)
    let part = _FinalizedOuter(4).part
    if not _scratch.reuses_storage() then @pony_exitcode(117) end
    _DroppedFinalizer._check(part.data, 4)

actor \nodoc\ _DropsPointerHolder
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    _FinalizedPointerHolder
    if not _scratch.reuses_storage() then @pony_exitcode(118) end
    @pony_triggergc(@pony_ctx())
    _check_finalized()

  be _check_finalized() =>
    if @final_count() != 1 then @pony_exitcode(113) end
