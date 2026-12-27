class Holder[A]
  let pair: (A, A)

  new create(a: A, b: A) =>
    pair = (consume a, consume b)

class Cell[A]
  var item: A

  new create(a: A) =>
    item = consume a

// `first` reads a pair before an `iftype` narrows its type. `item` returns a
// value whose capability depends on the type argument. Each value is unique
// where only one reference to it can exist, and shared where two can.
primitive Take
  fun first[A: Any #any](h: Holder[A] iso): (String iso^ | None) =>
    let p = (consume h).pair
    iftype A <: String iso then
      (consume p)._1
    else
      None
    end

  fun item[T: Holder[U8] iso, A: Any ref](c: Cell[A] iso): T^->A =>
    (consume c).item

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    match Take.first[String iso](
      recover Holder[String iso]("one".clone(), "two".clone()) end)
    | let s: String iso =>
      s.append(" is mutable")
      _out.print(consume s)
    end

    match Take.first[String ref](
      recover Holder[String ref](String, String) end)
    | None => _out.print("a pair of refs gives nothing")
    end

    let unique: String iso =
      Take.item[Holder[U8] iso, String ref](
        recover Cell[String ref]("three".clone()) end)
    unique.append(" is mutable")
    _out.print(consume unique)

    (let a: String val, let b: String val) =
      Take.item[Holder[U8] iso, (String ref, String ref)](
        recover
          let s: String ref = "four".clone()
          Cell[(String ref, String ref)]((s, s))
        end)
    _out.print(a + " and " + b + " are the same: " + (a is b).string())
