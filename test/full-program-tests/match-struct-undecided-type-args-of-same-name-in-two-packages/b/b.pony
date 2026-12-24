use "../p"

interface Grow[A]
  fun f(): Grow[W[A]]

type Two is Grow[U8]

class HasTwo
  let s: S[Two] = S[Two]

primitive CallB
  fun apply(): String => Array[HasTwo].size().string()
