class \c_api\ val Square
  """
  A square. C calls `area` on it.
  """
  let _side: I64

  new val create(side: I64) => _side = side
  fun area(): I64 => _side * _side
