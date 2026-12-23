primitive JoinedStrings
  fun two(): String =>
    "a" +
      "b"

  fun three(x: U32): String =>
    x.string() + "a" +
      "b"

  fun in_call(): String =>
    same("a" +
      "b")

  fun same(s: String): String => s
