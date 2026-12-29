class PartialReceiver
  // b has the position of the bound 1 in partial.pony.
  fun foo(a: U32,   b: U32): U32 => a + b

  fun take[A](amount: A) => None
  fun call() => this.>take[U32](where amount = 1)

  // b has the position of the assigned 2 in partial.pony.
  fun bar(b: U32): U32 => b

  fun ref update(index: U32, value: U32) => None
  fun ref test() =>
    this(where index = 1) = 2
    this.update(where index = 3, value = 4)
