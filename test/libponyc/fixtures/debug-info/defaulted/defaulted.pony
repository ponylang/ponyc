"""
A package whose trait has a method with a default argument.
"""

trait Defaulted
  """
  Its method has a body and a default argument.
  """

  fun h(x: U64 = U64(5) + U64(6)): U64 => x
