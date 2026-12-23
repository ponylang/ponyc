// Not inlined, so with ThinLTO this method stays in this package's module.
primitive Other
  fun \noinline\ apply(n: USize): Array[U8] =>
    Array[U8].init(1, n)
