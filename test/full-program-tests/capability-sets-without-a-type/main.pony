// Type parameters with a capability set and no type in their constraints get
// type arguments, and some of those aren't a subtype of Any.

class \nosupertype\ Hidden
  let n: U8
  new create(n': U8) => n = n'

struct Pair
  let n: U8
  new create(n': U8) => n = n'

class Text
  let n: U8
  new create(n': U8) => n = n'

interface Producer[A: #any*]
  fun ref next(): A

class HiddenOnes is Producer[Hidden iso^]
  fun ref next(): Hidden iso^ => recover Hidden(4) end

class Same[A] is Producer[A!]
  let _a: A
  new create(a: A) => _a = consume a
  fun ref next(): A! => _a

class Shared[A: #share]
  let _a: A
  new create(a: A) => _a = a
  fun twice(): (A, A) => (_a, _a)

primitive Kind
  fun apply[A: #read](): U8 =>
    iftype A <: Hidden val then 1
    elseif A <: Text val then 2
    else 0 end

  fun of[A: #read](a: A): U8 =>
    match a
    | let h: Hidden box => 10 + h.n
    | let t: Text box => 20 + t.n
    | (let p: Pair box, let h: Hidden box) => 30 + p.n + h.n
    else 0
    end

  fun is_an_any[A: #share](a: A): Bool =>
    match a | let any: Any tag => true else false end

  fun of_union[A: (Text ref | #share)](a: A): U8 =>
    iftype A <: Any ref then
      let text: Text ref = a
      text.n
    else
      100
    end

trait Named[A: #share]
  // A class that inherits these has to get the one for its type argument.
  fun name(): U8 iftype A <: Hidden val => 1
  fun name(): U8 => 2

class Holder[A: #share] is Named[A]

interface Maker[A]
  fun make(): A

class val HiddenMaker is Maker[Hidden val]
  let _hidden: Hidden val
  new val create(hidden: Hidden val) => _hidden = hidden
  fun make(): Hidden val => _hidden

primitive Made
  fun apply[A: #share](maker: Maker[A] val): Bool =>
    match maker | let h: HiddenMaker => true else false end

actor Main
  let _out: OutStream

  new create(env: Env) =>
    _out = env.out
    let hidden: Hidden val = recover Hidden(1) end
    let text: Text val = recover Text(2) end
    let pair: Pair val = recover Pair(3) end

    let made: Hidden iso = HiddenOnes.next()
    show("made", made.n)
    show("same", if Same[Hidden val](hidden).next() is hidden then 1 else 0 end)
    (let a, let b) = Shared[Hidden val](hidden).twice()
    show("shared", if (a is hidden) and (b is hidden) then 1 else 0 end)

    show("iftype hidden", Kind[Hidden val]())
    show("iftype text", Kind[Text val]())
    show("iftype tuple", Kind[(Hidden val, Text val)]())
    show("iftype box", Kind[Text box]())

    show("match hidden", Kind.of[Hidden val](hidden))
    show("match text", Kind.of[Text val](text))
    show("match tuple", Kind.of[(Pair val, Hidden val)]((pair, hidden)))
    show("any hidden", if Kind.is_an_any[Hidden val](hidden) then 1 else 0 end)
    show("any text", if Kind.is_an_any[Text val](text) then 1 else 0 end)

    show("union text", Kind.of_union[Text ref](Text(7)))
    show("union hidden", Kind.of_union[Hidden val](hidden))

    show("specialized hidden", Holder[Hidden val].name())
    show("specialized text", Holder[Text val].name())
    show("maker", if Made[Hidden val](HiddenMaker(hidden)) then 1 else 0 end)

  fun show(name: String, value: U8) =>
    _out.print(name + ": " + value.string())
