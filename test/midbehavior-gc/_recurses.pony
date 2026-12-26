trait \nodoc\ _Recurses
  """
  Its methods recurse with an omitted argument.
  """
  fun last(a: USize = 1): USize

  fun walk(n: USize, step: USize = 1): USize =>
    let buffer = Array[U8].init(0, (n % 8) + 64)
    if buffer.size() == 0 then return 0 end
    if n == 0 then last() else walk(n - step) end

  fun counted(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then plus(counted(n - 1)) else 0 end

  fun plus(n: USize, by: USize = 1): USize => n + by
