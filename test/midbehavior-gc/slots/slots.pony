"""
A struct whose store is in another package than the midbehavior-gc modes.
"""
use @native_slot[Slot iso^]()

class \nodoc\ val Leaf
  let value: U64

  new val create(value': U64) => value = value'

struct \nodoc\ Slot
  var leaf: Leaf = Leaf(1)

  fun ref set(leaf': Leaf) => leaf = leaf'

primitive \nodoc\ Slots
  // The foreign function's memory is zeroed, and sending the slot traces the
  // leaf without a null check, so the slot needs a leaf first.
  fun native(): Slot iso^ =>
    let slot = @native_slot()
    slot.set(Leaf(1))
    consume slot
