trait B04Foo
  fun make(): String => B04Helper.name()

primitive B04Helper
  fun name(): String => "helper"

trait B06Foo
  fun make(): String => B06Helper.name()

primitive B06Helper
  fun name(): String => "lib.Helper"

trait B08Foo
  fun make(): String =>
    let f = {(): String => B08Helper.name()}
    f()

primitive B08Helper
  fun name(): String => "lib.Helper"

trait B11Foo
  fun f(): String =>
    let g = {(): String => let c: U8 = 3; c.string()}
    g()

type B13Num is (U8 | U16)

trait B13Foo
  fun make(): String =>
    let n: B13Num = U8(1)
    let f = {(): String => match n | let x: U8 => "u8" else "u16" end}
    f()

class B13Inside is B13Foo

type B14Num is (U8 | U16)

trait B14Foo
  fun make(): String =>
    let n: B14Num = U8(1)
    let f = {(): String => match n | let x: U8 => "u8" else "u16" end}
    f()

class B14Inside is B14Foo

trait B15Foo
  fun make(): String =>
    let f = {(h: B15Helper): String => h.name()}
    f(B15Helper)

primitive B15Helper
  fun name(): String => "lib.Helper"

trait B18T
  fun m[B: Stringable val](b: B): Stringable val =>
    object val is Stringable
      fun string(): String iso^ => recover String .> append(b.string()) end
    end

trait B19T
  fun m[B19B: Stringable val](b: B19B): Stringable val =>
    object val is Stringable
      fun string(): String iso^ => recover String .> append(b.string()) end
    end

trait B20T
  fun m[B20B: Stringable val](b: B20B): Stringable val =>
    let s: String val = b.string()
    object val is Stringable
      fun string(): String iso^ => s.clone()
    end

class B21Helper
  new create() => None
  fun name(): String => "lib.Helper"
trait B21Foo
  fun make(): String =>
    let f = B21Helper~create()
    f().name()
