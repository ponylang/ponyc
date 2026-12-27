primitive _D01Priv
  fun one(): U8 => 1
  fun two(): U8 => 2

trait D01T0[A]
  fun g(x: U8 = _D01Priv.one()): U8
  fun g(x: U8 = _D01Priv.two()): U8 iftype A <: U8

primitive _D02Priv
  fun v(): U8 => 8

interface D02I0
  fun h(y: U8 = _D02Priv.v()): U8

trait D03G0[A: Integer[A] val]
  fun m(x: A = A.max_value()): A

trait D24Foo
  fun make(h: D24Helper = D24Helper): String => h.name()

primitive D24Helper
  fun name(): String => "lib.Helper"

primitive D35Helper
  fun tag tagit(s: String): String => "lib:" + s

trait D35T
  fun show(s: String, f: {(String): String} val = {(x: String): String => D35Helper.tagit(x)}): String =>
    f(s)

primitive D36Helper
  fun tag tagit(s: String): String => "lib:" + s

trait D36T
  fun show(s: String, f: {(String): String} val = {(x: String): String => D36Helper.tagit(x)}): String =>
    f(s)
