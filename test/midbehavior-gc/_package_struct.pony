use "slots"

// The stores in this file are in a method of another package. An optimized
// build only inlines that method, and removes a check that it doesn't need, at
// link time.
actor \nodoc\ _PackageNativeStruct
  embed _scratch: _Scratch = _Scratch
  let _slot: Slot iso
  let _store: Bool

  // The slot is in a foreign function's memory, as in `_NativeStruct`.
  new create(slot: Slot iso, store: Bool) =>
    _slot = consume slot
    _store = store
    _run()

  // The store must stop collection during behaviors. Without the store, the
  // behavior collects.
  be _run() =>
    if _store then _slot.set(Leaf(0x8036)) end
    let reused = _scratch.reuses_storage()
    if reused == _store then @pony_exitcode(100) end
    if _store and (_slot.leaf.value != 0x8036) then @pony_exitcode(101) end

actor \nodoc\ _PackageLocalStruct
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    let value = _build(0x8037)
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(102) end
    if value != 0x8037 then @pony_exitcode(103) end

  // An optimized build can put the slot on the stack, which is outside the
  // Pony heap. If the store still had its check then, it would stop collection
  // during behaviors.
  fun \noinline\ _build(value: U64): U64 =>
    let slot = Slot
    slot.set(Leaf(value))
    slot.leaf.value
