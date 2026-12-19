use @native_slot[_Slot iso^]()

struct \nodoc\ _Slot
  // A `val` leaf, so that an actor can read it through an `iso` slot.
  var leaf: _Leaf val = recover val _Leaf(1) end

actor \nodoc\ _OwnHeapStruct
  embed _scratch: _Scratch = _Scratch
  let _slot: _Slot = _Slot
  let _leaves: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // A frame with a parameter or a local whose type is a struct doesn't
  // collect. That is why the behaviors in this file that have to collect reach
  // each slot only through a field of the actor.
  be _run() =>
    _slot.leaf = recover val _Leaf(0x7090) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(67) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(79) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _slot.leaf.value != 0x7090 then @pony_exitcode(68) end

actor \nodoc\ _ActorEmbedStruct
  embed _scratch: _Scratch = _Scratch
  embed _slot: _Slot = _Slot
  let _leaves: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // The slot is inside this actor's own memory, which is not in a heap chunk.
  // The actor's trace function traces the slot, so a store into it doesn't
  // stop collection during behaviors.
  be _run() =>
    _slot.leaf = recover val _Leaf(0x7095) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(80) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(85) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _slot.leaf.value != 0x7095 then @pony_exitcode(86) end

actor \nodoc\ _ActorEmbedClassStruct
  embed _scratch: _Scratch = _Scratch
  embed _holder: _SlotHolder = _SlotHolder
  let _leaves: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // The slot is inside a class that is inside this actor's own memory.
  be _run() =>
    _holder.slot.leaf = recover val _Leaf(0x8031) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(87) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _holder.slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(88) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _holder.slot.leaf.value != 0x8031 then @pony_exitcode(89) end

struct \nodoc\ _SlotOuter
  // Puts the slot at an offset inside the outer struct.
  var pad: U64 = 0
  embed slot: _Slot = _Slot

actor \nodoc\ _ActorEmbedStructStruct
  embed _scratch: _Scratch = _Scratch
  embed _outer: _SlotOuter = _SlotOuter
  let _leaves: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // The slot is inside a struct that is inside this actor's own memory.
  be _run() =>
    _outer.slot.leaf = recover val _Leaf(0x8032) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(90) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _outer.slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(91) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _outer.slot.leaf.value != 0x8032 then @pony_exitcode(92) end

class \nodoc\ _SlotHolder
  embed slot: _Slot = _Slot

actor \nodoc\ _ClassEmbedStruct
  embed _scratch: _Scratch = _Scratch
  let _holder: _SlotHolder = _SlotHolder
  let _leaves: Array[_Leaf] = Array[_Leaf]

  new create() => _run()

  // The slot is inside a class in this actor's heap, so the field's address
  // is not the start of an allocation.
  be _run() =>
    _holder.slot.leaf = recover val _Leaf(0x7096) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(81) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _holder.slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(82) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _holder.slot.leaf.value != 0x7096 then @pony_exitcode(83) end

actor \nodoc\ _NativeStruct
  embed _scratch: _Scratch = _Scratch
  let _slot: _Slot iso
  let _store: Bool

  // The slot is in memory that a foreign function owns. Main gets it from that
  // function, so that this actor calls no function that can retain a pointer.
  new create(slot: _Slot iso, store: Bool) =>
    _slot = consume slot
    _store = store
    _run()

  // The foreign function can use the slot after this actor drops it, and the
  // collector can't see that use, so the store must stop collection during
  // behaviors. Without the store, the behavior collects.
  be _run() =>
    if _store then _slot.leaf = recover val _Leaf(0x7091) end end
    let reused = _scratch.reuses_storage()
    if reused == _store then @pony_exitcode(69) end
    if _store and (_slot.leaf.value != 0x7091) then @pony_exitcode(70) end

actor \nodoc\ _HeapThenNativeStruct
  embed _scratch: _Scratch = _Scratch
  let _heap: _Slot = _Slot
  let _native: _Slot iso

  // The second slot is in a foreign function's memory, as in `_NativeStruct`.
  new create(native: _Slot iso) =>
    _native = consume native
    _run()

  // A store into a slot in this actor's heap doesn't stop collection during
  // behaviors. The store into the foreign function's memory, which comes
  // after it, must still do so.
  be _run() =>
    _heap.leaf = recover val _Leaf(0x7097) end
    _native.leaf = recover val _Leaf(0x7098) end
    let reused = _scratch.reuses_storage()
    if reused then @pony_exitcode(84) end

actor \nodoc\ _OtherHeapStruct
  embed _scratch: _Scratch = _Scratch
  let _slot: _Slot iso
  let _leaves: Array[_Leaf] = Array[_Leaf]

  // The slot is in Main's heap.
  new create(slot: _Slot iso) =>
    _slot = consume slot
    _run()

  be _run() =>
    _slot.leaf = recover val _Leaf(0x7092) end
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(71) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _slot.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(72) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _slot.leaf.value != 0x7092 then @pony_exitcode(73) end

actor \nodoc\ _OtherHeapValStruct
  embed _scratch: _Scratch = _Scratch
  let _leaves: Array[_Leaf] = Array[_Leaf]
  // A struct can't be a member of a union, so the field starts with a slot of
  // this actor's own.
  var _frozen: _Slot val = recover val _Slot end

  // The slot is in Main's heap.
  be freeze(slot: _Slot iso) =>
    slot.leaf = recover val _Leaf(0x7093) end
    _frozen = consume slot
    _check()

  be _check() =>
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(74) end
    // Only the slot refers to the leaf. If the collection freed the leaf, one
    // of these leaves gets its storage.
    let stored = digestof _frozen.leaf
    var i: USize = 0
    while i < 4096 do
      let leaf = _Leaf(0)
      if (digestof leaf) == stored then @pony_exitcode(75) end
      _leaves.push(leaf)
      i = i + 1
    end
    if _frozen.leaf.value != 0x7093 then @pony_exitcode(76) end

actor \nodoc\ _LocalStruct
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    let value = _build(0x7094)
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(77) end
    // The leaf is garbage when `_build` returns, so this checks the store and
    // the load, not what the collection keeps.
    if value != 0x7094 then @pony_exitcode(78) end

  // The slot doesn't outlive this call, and the store goes straight into the
  // new slot. An optimized build needs no check for that store and can put
  // the slot on the stack.
  fun \noinline\ _build(value: U64): U64 =>
    let slot = _Slot
    slot.leaf = recover val _Leaf(value) end
    slot.leaf.value

// In `_LocalStructChoice`, `_LocalStructLoop` and `_LocalStructCallee`, a
// method makes slots that don't outlive the call, and stores into one through
// a path on which an optimized build can't prove that the destination is a new
// slot. The store keeps its check. A slot on the stack is outside the Pony
// heap, so if a slot with a checked store were on the stack, the store would
// stop collection during behaviors.
actor \nodoc\ _LocalStructChoice
  embed _scratch: _Scratch = _Scratch
  var _n: U64 = 3

  new create() => _run()

  be _run() =>
    let value = _build(0x8033, _n > 2)
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(93) end
    if value != 0x8033 then @pony_exitcode(94) end

  // The store goes into one of two slots.
  fun \noinline\ _build(value: U64, first: Bool): U64 =>
    let a: _Slot ref = _Slot
    let b: _Slot ref = _Slot
    let slot = if first then a else b end
    slot.leaf = recover val _Leaf(value) end
    slot.leaf.value

actor \nodoc\ _LocalStructLoop
  embed _scratch: _Scratch = _Scratch
  var _n: U64 = 3

  new create() => _run()

  be _run() =>
    let value = _build(0x8034, _n)
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(95) end
    if value != 0x8034 then @pony_exitcode(96) end

  // The loop replaces the slot that the stores go into.
  fun \noinline\ _build(value: U64, n: U64): U64 =>
    var slot: _Slot ref = _Slot
    var i: U64 = 0
    while i < n do
      slot.leaf = recover val _Leaf(value + i) end
      if (i and 1) == 0 then slot = _Slot end
      i = i + 1
    end
    slot.leaf = recover val _Leaf(value) end
    slot.leaf.value

actor \nodoc\ _LocalStructCallee
  embed _scratch: _Scratch = _Scratch

  new create() => _run()

  be _run() =>
    let value = _build(0x8035)
    let reused = _scratch.reuses_storage()
    if not reused then @pony_exitcode(97) end
    if value != 0x8035 then @pony_exitcode(98) end

  fun \noinline\ _build(value: U64): U64 =>
    let slot: _Slot ref = _Slot
    _set(slot, value)
    slot.leaf.value

  // The store is in a method that gets the slot as an argument, and it keeps
  // its check. The slot stays on the heap because the call to this method can
  // capture the slot.
  fun \noinline\ _set(slot: _Slot, value: U64) =>
    slot.leaf = recover val _Leaf(value) end
