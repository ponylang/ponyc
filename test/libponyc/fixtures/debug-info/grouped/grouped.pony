"""
A package whose trait has a method with a general body and a body for U8.
"""

trait Grouped
  """
  Gives g a general body and a body for U8.
  """
  fun g[A: Any val](a: A): U64 =>
    1

  fun g[A: Any val](a: A): U64 iftype A <: U8 val =>
    let b: U64 = 2
    b
