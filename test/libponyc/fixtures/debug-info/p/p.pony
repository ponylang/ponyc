"""
Default arguments on lines 22 and 23. Those lines are past the last line of
the test source that calls P's methods.
"""













primitive P
  """
  A primitive whose methods have default arguments.
  """
  fun f(x: U64 = U64(7) + U64(1)): U64 => x
  fun g(x: U64 = (let y = U64(3); y + U64(1))): U64 => x
