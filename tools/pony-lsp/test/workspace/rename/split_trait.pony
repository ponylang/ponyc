trait RenameSplit[A]
  fun kind(): String => "any"
  fun size(): U32 => 1
  fun size(): U32 iftype A <: U8 => 2
