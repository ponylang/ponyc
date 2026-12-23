class RenameSplitClass[A] is RenameSplit[A]
  fun call_kind(): String =>
    kind()

  fun size(): U32 => 3

  fun kind(): String iftype A <: U8 =>
    let split_name = RenameSplitNames.byte()
    split_name

primitive RenameSplitNames
  fun byte(): String => "byte"
