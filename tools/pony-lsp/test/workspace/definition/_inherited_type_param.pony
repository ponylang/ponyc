class _InheritsTypeParam is _HasTypeParam[Array[String val] val]

trait _HasTypeParam[A: Any val]
  fun f[B: A, C: (A | None) = None](b: B, c: C): B =>
    b
