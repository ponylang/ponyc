/* é☺😀 */ trait NonAsciiTrait
  fun size(): USize => 1

/* é☺😀 */ class NonAscii is NonAsciiTrait
  /* é☺😀 */ fun greet(name: String, sign: String = "é"): String =>
    "é" + name + sign

  fun later(): {(U32): U32} val =>
    /* é☺😀 */ {(x: U32): U32 => x + 1}

class NonAsciiUser
  fun use_greeter(): String =>
    let greeter = NonAscii
    let text = "é☺😀" + greeter.greet("ü"); let count = U32(1)
    /* 😀 */ text + count.string() + greeter.greet("☺", "é")

  fun greet_once(greeter: NonAscii): String =>
    /* é☺😀 */ greeter.greet("a")
