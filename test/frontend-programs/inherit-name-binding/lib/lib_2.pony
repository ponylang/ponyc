use u = "../ua"

trait B01X
  fun m[A: Stringable val](a: A): String =>
    let s = a.string()
    u.B01Thing.name() + " " + s

trait B02Foo
  fun make(): String => u.B02Thing.name()

trait B05Foo
  fun make(): String => u.B05Thing.name()

trait B16Foo
  fun make(): String => u.B16Thing.name()
