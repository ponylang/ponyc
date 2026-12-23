"""
The trait of the split_method_group fixture.
"""
trait Sized[A]
  """
  Has a method without versions and a specialized one.
  """
  fun kind(): U32 => 1
  fun size(): U32 => 2
  fun size(): U32 iftype A <: U8 => 3
