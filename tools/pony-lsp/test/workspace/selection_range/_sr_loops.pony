class _SrLoops
  fun two_iterators(left: Array[U8], right: Array[U8]) =>
    for (a, b) in (left.values(), right.values()) do
      a + b
    end
