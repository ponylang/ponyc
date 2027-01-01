// An iftype with a tuple as the condition of one type parameter. In the then
// branch, a value of that type parameter is that tuple.

type Pair is (U8, U8)

// The elements of these have different layouts, so a value is boxed.
type Numbers is ((U8, U8) | (U16, U16))
type Mixed is ((U8, U8) | (String, String))

class Counter
  var n: U8
  new create(n': U8) => n = n'
  fun get(): U8 => n
  fun ref inc() => n = n + 1

class Hold[A]
  var item: A
  new create(a: A) => item = consume a
  fun box peek(): this->A => item

class Disposable
  let _out: OutStream
  new create(out: OutStream) => _out = out
  fun dispose() => _out.print("disposed")

primitive Show
  fun apply(x: Any val): String =>
    match x
    | let n: U8 => "U8 " + n.string()
    | let n: U16 => "U16 " + n.string()
    | let s: String => s
    else
      "?"
    end

// The type argument can be another tuple than the one in the condition, or a
// union of tuples.
primitive AnyPair
  fun select[A: Any val](a: A): String =>
    iftype A <: (Any val, Any val) then
      Show(a._1) + ", " + Show(a._2)
    else
      "not a pair"
    end

  fun destructure[A: Any val](a: A): String =>
    iftype A <: (Any val, Any val) then
      (let x, let y) = a
      Show(x) + ", " + Show(y)
    else
      "not a pair"
    end

// A condition and a guard that a class inherits.
trait Inherited[A: Any val]
  fun second(a: A): String =>
    iftype A <: (Any val, U8) then a._2.string() else "no" end

  fun sum[B: Any val](b: B): String => "other"

  fun sum[B: Any val](b: B): String iftype B <: (U8, U8) =>
    (b._1 + b._2).string()

class Inherits[X: Any val] is Inherited[X]

primitive Operators
  fun same[A: Any val](a: A): String =>
    iftype A <: (Any val, Any val) then
      let same_element = {(): Bool => a._1 is a._1 }
      (same_element() and (digestof a == digestof a) and (a is a)).string()
    else
      "not a pair"
    end

  fun cast[A: Any val](a: A): String =>
    iftype A <: ((U8, U8) | None) then
      try
        (let x, let y) = a as (U8, U8)
        (x + y).string()
      else
        "none"
      end
    else
      "other"
    end

// The value that an element is taken from can come from any expression. Its
// layout is the one of the type argument, and not the one of the condition.
primitive Receivers
  fun apply[A: Any val](a: A, h: Hold[A], yes: Bool): String =>
    var v: A = a

    iftype A <: (Any val, Any val) then
      let all = [
        Show((consume a)._2)
        Show((None; v)._2)
        Show((if yes then v else h.item end)._2)
        Show((try if yes then v else error end else v end)._2)
        Show((match yes | true => v else h.item end)._2)
        Show((while yes do break v else v end)._2)
        Show((recover val v end)._2)
        Show((v = h.item)._2)
        Show((h.item = v)._2)
        Show(h.item._2)
        Show(h.peek()._2)
        Show(same[A](v)._2)
        Show((v, U8(1))._1._2)
        Show(((U8(1), v), U8(1))._1._2._2)
      ]

      // They are all the same element.
      for s in all.values() do
        try if s != all(0)? then return "different: " + s end end
      end

      all.size().string() + " times " + try all(0)? else "?" end
    else
      "not a pair"
    end

  fun same[A: Any val](a: A): A => a

  // A union of a tuple and an alias for an equal one.
  fun of_union(u: (Pair | (U8, U8))): U8 => (None; u)._2

primitive Nested
  fun apply[A: Any val](a: A): String =>
    iftype A <: ((U8, U8) | None) then
      iftype A <: (Any val, Any val) then
        (let x, let y) = a
        "pair " + (x + y + a._1).string()
      else
        "none"
      end
    else
      "other"
    end

  fun combined[A: Any val](a: A): String =>
    iftype A <: (((U8, U8) | None) & (Any val, Any val)) then
      (a._1 + a._2).string()
    else
      "other"
    end

  fun union[A: Any val](a: A): String =>
    iftype A <: ((U8, U8) | (U16, U16)) then
      (let x, let y) = a
      Show(x) + ", " + Show(y)
    else
      "other"
    end

  // A value with a type that can't be written outside keeps its own type.
  fun kept[A: Any val](a: A): A =>
    let r: A = iftype A <: ((#read, U8) | String val) then a else a end
    r

primitive Numeric
  fun sum[A: Any val](a: A): U8 =>
    iftype A <: (U8, U8) then
      (let x, let y) = a
      x + y + a._1 + a._2
    else
      0
    end

  fun nested[A: Any val](a: A): U8 =>
    iftype A <: ((U8, U8), U8) then
      ((let x, let y), let z) = a
      x + y + z + a._1._2
    else
      0
    end

  fun fields[A: Any val](h: Hold[A]): U8 =>
    iftype A <: (U8, U8) then
      (let x, let y) = h.item
      x + y + h.item._1 + h.peek()._2
    else
      0
    end

  fun values[A: Any val](a: Array[A]): U8 =>
    var n: U8 = 0

    iftype A <: (U8, U8) then
      for (x, y) in a.values() do
        n = n + (x * y)
      end
    end

    n

  fun assign[A: Any val](a: A): U8 =>
    var x: U8 = 0
    var y: U8 = 0
    iftype A <: (U8, U8) then (x, y) = a end
    (x * 10) + y

  fun both[A: Any val](a: A): String =>
    iftype A <: ((Stringable val, Any val) & (Any val, Stringable val)) then
      a._1.string() + " and " + a._2.string()
    else
      "not both"
    end

// Each element has its own capability.
primitive Capabilities
  fun mutate[A](a: A): U8 =>
    iftype A <: (Counter ref, U8) then
      a._1.inc()
      (let c, _) = a
      c.inc()
      a._1.get()
    else
      0
    end

  fun move[A](a: A): U8 =>
    iftype A <: (Counter iso, U8) then
      (let c, let n) = consume a
      let d: Counter iso = consume c
      d.get() + n
    else
      0
    end

  fun move_one[A](a: A): U8 =>
    iftype A <: (Counter iso, U8) then
      let c: Counter iso = (consume a)._1
      c.get()
    else
      0
    end

  fun read[A](a: A): U8 =>
    iftype A <: (Counter #read, U8) then a._1.get() else 0 end

  fun aliased[A](a: A): U8 =>
    iftype A! <: (Counter tag, U8) then a._2 else 0 end

  fun consumed[A](a: A): U8 =>
    iftype A^ <: (Counter iso^, U8) then
      let c: Counter iso = (consume a)._1
      c.get()
    else
      0
    end

  fun leave[A](a: A): U8 =>
    let r = iftype A <: (Counter ref, U8) then consume a else None end

    match consume r
    | (let c: Counter ref, let n: U8) => c.inc(); c.get() + n
    | None => 0
    end

  fun dispose_both[A](a: A) =>
    iftype A <: (Disposable ref, Disposable ref) then
      with (d, e) = a do None end
    end

primitive Guards
  fun apply[A: Any val](a: A): String iftype A <: (U8, U8) =>
    "pair " + (a._1 + a._2).string()

  fun apply[A: Any val](a: A): String iftype A <: ((String, U8) | None) =>
    match a
    | (let s: String, let n: U8) => s + n.string()
    | None => "none"
    end

  fun apply[A: Any val](a: A): String => "other"

// In the branch, a tuple can be a value of the type parameter.
primitive Writes
  fun literal[A](a: A): A =>
    iftype A <: Pair then (7, 9) else consume a end

  fun swap[A: Any val](a: A): A =>
    iftype A <: Pair then
      (let x, let y) = a
      (y, x)
    else
      a
    end

  fun nested[A](a: A): A =>
    iftype A <: (Pair, String) then ((1, 2), "n") else consume a end

  fun array[A](a: A): A^ =>
    iftype A <: (U16, Array[U8] val) then
      (300, [1; 2; 3])
    else
      consume a
    end

  fun moved[A](a: A): A^ =>
    iftype A <: (Counter iso, U8) then
      (recover Counter(41) end, 1)
    else
      consume a
    end

  fun field[A](h: Hold[A]) =>
    iftype A <: (Counter ref, U8) then
      let c = Counter(5)
      h.item = (c, 6)
      c.inc()
    end

  fun sums[A: Any val](a: A): String =>
    var s = ""

    iftype A <: Pair then
      let all: Array[A] = [(1, 2); a; (3, 4)]
      for x in all.values() do s = s + (x._1 + x._2).string() + ";" end
    end

    s

  fun loop[A: Any val](a: A): A =>
    iftype A <: Pair then
      var t: A = a
      while t._1 < 10 do t = (t._1 * 2, t._2 + 1) end
      t
    else
      a
    end

// A number in a pattern gets the type of the element.
primitive NumberPatterns
  fun pair[A: Any val](a: A): String =>
    iftype A <: Pair then
      match a
      | (_, 7) => "seven"
      | (1, let y: U8) => "one " + y.string()
      else
        "other"
      end
    else
      "not a pair"
    end

  fun sizes[A: Any val](a: A): String =>
    iftype A <: (String, U16) then
      match a
      | ("a", 300) => "a 300"
      | (let s: String, 5) => s + " 5"
      else
        "other"
      end
    else
      "not a pair"
    end

  // The first element has another layout in each type argument.
  fun boxed[A: Any val](a: A): String =>
    iftype A <: (Any val, U8) then
      match a
      | (_, 7) => "seven"
      else
        "other"
      end
    else
      "not a pair"
    end

// The type argument of a trait can be a tuple too.
interface val TakesX[X]
  fun take[Y: X](y: X): String

class val TakesY[X]
  new val create() => None
  fun take[Y: X](y: Y): String => "taken"

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out

    _out.print(AnyPair.select[Numbers]((U16(700), U16(5))))
    _out.print(AnyPair.select[Numbers]((U8(7), U8(5))))
    _out.print(AnyPair.select[Mixed](("a", "b")))
    _out.print(AnyPair.select[(U8, U16)]((1, 2)))
    _out.print(AnyPair.select[U8](1))
    _out.print(AnyPair.destructure[Numbers]((U16(700), U16(5))))
    _out.print(AnyPair.destructure[Mixed](("a", "b")))
    _out.print(AnyPair.destructure[(U8, U16)]((1, 2)))

    _out.print(Receivers[(U8, U16)]((1, 2), Hold[(U8, U16)]((1, 2)), true))
    _out.print(Receivers[Numbers]((U16(3), U16(700)),
      Hold[Numbers]((U16(3), U16(700))), true))
    _out.print(Receivers[Mixed](("a", "b"), Hold[Mixed](("a", "b")), true))
    _out.print(Receivers.of_union((1, 9)).string())

    _out.print(Nested[(U8, U8)]((1, 2)))
    _out.print(Nested[None](None))
    _out.print(Nested.combined[(U8, U8)]((1, 2)))
    _out.print(Nested.combined[None](None))
    _out.print(Nested.union[Numbers]((U16(3), U16(700))))
    _out.print(Nested.union[(U8, U8)]((1, 2)))
    match Nested.kept[((String, U8) | String)](("kept", 5))
    | (let s: String, let n: U8) => _out.print(s + n.string())
    | let s: String => _out.print("wrong")
    end

    _out.print(Numeric.sum[(U8, U8)]((1, 2)).string())
    _out.print(Numeric.sum[Pair]((3, 4)).string())
    _out.print(Numeric.nested[(Pair, U8)](((1, 2), 3)).string())
    _out.print(Numeric.fields[Pair](Hold[Pair]((1, 2))).string())
    _out.print(Numeric.values[Pair]([(1, 2); (3, 4)]).string())
    _out.print(Numeric.assign[Pair]((1, 2)).string())
    _out.print(Numeric.both[(U8, U16)]((1, 2)))

    let c: Counter ref = Counter(3)
    _out.print(Capabilities.mutate[(Counter ref, U8)]((c, 5)).string())
    _out.print(c.get().string())
    _out.print(Capabilities.move[(Counter iso, U8)](
      (recover Counter(4) end, 7)).string())
    _out.print(Capabilities.move_one[(Counter iso, U8)](
      (recover Counter(4) end, 7)).string())
    _out.print(Capabilities.read[(Counter ref, U8)]((c, 5)).string())
    _out.print(Capabilities.read[(Counter val, U8)](
      (recover val Counter(8) end, 5)).string())
    _out.print(Capabilities.aliased[(Counter iso, U8)](
      (recover Counter(4) end, 9)).string())
    _out.print(Capabilities.consumed[(Counter iso, U8)](
      (recover Counter(4) end, 9)).string())
    _out.print(Capabilities.consumed[(Counter ref, U8)]((c, 9)).string())
    _out.print(Capabilities.leave[(Counter ref, U8)]((c, 5)).string())

    let d: Disposable ref = Disposable(_out)
    Capabilities.dispose_both[(Disposable ref, Disposable ref)]((d, d))

    _out.print(Guards[Pair]((1, 2)))
    _out.print(Guards[(String, U8)](("s", 1)))
    _out.print(Guards[((String, U8) | None)](None))
    _out.print(Guards[U8](1))

    _out.print(Inherits[(String, U8)].second(("x", 3)))
    _out.print(Inherits[((U16, U8) | (String, U8))].second((U16(700), 4)))
    _out.print(Inherits[U8].second(1))
    _out.print(Inherits[U8].sum[Pair]((3, 4)))
    _out.print(Inherits[U8].sum[U8](3))
    _out.print(Operators.same[Numbers]((U16(3), U16(700))))
    _out.print(Operators.same[(U8, String)]((3, "x")))
    _out.print(Operators.cast[(Pair | None)]((3, 4)))
    _out.print(Operators.cast[(Pair | None)](None))

    _print_pair(Writes.literal[Pair]((1, 2)))
    _print_pair(Writes.swap[Pair]((1, 2)))
    _out.print(Writes.swap[String]("not swapped"))
    (let n, let s) = Writes.nested[(Pair, String)](((5, 5), "z"))
    _print_pair(n)
    _out.print(s)
    (let size, let xs) = Writes.array[(U16, Array[U8] val)]((1, [9]))
    _out.print(size.string() + " " + xs.size().string())
    (let moved, let one) = Writes.moved[(Counter iso, U8)](
      (recover Counter(1) end, 2))
    _out.print((moved.n + one).string())
    let h = Hold[(Counter ref, U8)]((Counter(1), 2))
    Writes.field[(Counter ref, U8)](h)
    _out.print(h.item._1.n.string() + " " + h.item._2.string())
    _out.print(Writes.sums[Pair]((10, 20)))
    _print_pair(Writes.loop[Pair]((3, 0)))

    _out.print(NumberPatterns.pair[Pair]((2, 7)))
    _out.print(NumberPatterns.pair[Pair]((1, 8)))
    _out.print(NumberPatterns.pair[Pair]((3, 8)))
    _out.print(NumberPatterns.pair[U8](7))
    _out.print(NumberPatterns.sizes[(String, U16)](("a", 300)))
    _out.print(NumberPatterns.sizes[(String, U16)](("b", 5)))
    _out.print(NumberPatterns.sizes[(String, U16)](("b", 6)))
    _out.print(NumberPatterns.boxed[((U8, U8) | (String, U8))](("s", 7)))
    _out.print(NumberPatterns.boxed[((U8, U8) | (String, U8))]((7, 6)))
    _out.print(NumberPatterns.boxed[(U64, U8)]((1, 7)))

    let takes: TakesX[Pair] = TakesY[Pair]
    _out.print(takes.take[Pair]((1, 2)))
    _print_if_takes_pair(TakesY[Pair])
    _print_if_takes_pair(TakesY[(U8, U16)])

    send[(Counter iso, U8)]((recover Counter(6) end, 1))
    send[U8](1)

  fun _print_pair(p: Pair) =>
    _out.print(p._1.string() + " " + p._2.string())

  fun _print_if_takes_pair(a: Any val) =>
    match a
    | let _: TakesX[Pair] => _out.print("takes a pair")
    else
      _out.print("takes something else")
    end

  fun tag send[A: Any #send](a: A) =>
    iftype A <: (Counter iso, U8) then
      receive(consume a)
    else
      receive(None)
    end

  be receive(a: ((Counter iso, U8) | None)) =>
    match consume a
    | (let c: Counter iso, let n: U8) => _out.print((c.get() + n).string())
    | None => _out.print("nothing")
    end
