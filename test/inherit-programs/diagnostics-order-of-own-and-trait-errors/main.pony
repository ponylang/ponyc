// lib's Foo.f() and Bar's own g() both return a String where U8 is declared.
// Bar provides Foo. Expects two errors in this order: Bar's g(), then Foo's
// f() in lib, with no note naming Bar.
use l = "lib"
class Bar is l.Foo
  fun g(): U8 => "main"
actor Main
  new create(env: Env) => None
