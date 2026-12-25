class _SrEarlier
  fun value(): U32 => 1

class _SrWrittenTypes
  new create() =>
    let inferred = _SrEarlier.value()
    let written: Array[U32] = [inferred]
    let f = {(): U32 => 3}
    var later: U32
    later = 2

  fun last(): U32 =>
    4

class _SrSets
  fun set[A](): U32 =>
    iftype A <: (#share | #send^) then 1 else 2 end
