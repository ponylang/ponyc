use @pony_exitcode[None](code: I32)
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

// `X iso` and `X iso^` are different type arguments for a type parameter with
// #send* or #any*. An `A!` is a tag for the first and an iso for the second. So
// the two need their own code, and the program uses the `X iso` one first and
// last. The exit code has one bit for each check that passes.

class Item
  let _parts: Array[Part] = Array[Part]
  new iso create(n: U64) => _parts.push(Part(n))
  fun ref add(n: U64) => _parts.push(Part(n))
  fun sum(): U64 =>
    var total: U64 = 0
    for part in _parts.values() do total = total + part.n end
    total

class Part
  let n: U64
  new create(n': U64) => n = n'

// The fields of the item are traced as an iso's or as a tag's.
actor Sink[A: Item #send*]
  let _done: {(A!)} val
  var _held: (A! | None) = None

  new create(done: {(A!)} val) => _done = done

  be put(item: A!) =>
    _held = consume item
    wait(20)

  be wait(turns: U32) =>
    Array[U64].init(0xDEAD, 512)
    @pony_triggergc(@pony_ctx())

    if turns > 0 then
      wait(turns - 1)
    else
      match _held = None
      | let item: A! => _done(consume item)
      end
    end

primitive Take
  fun apply[A: Item #send*](item: A!): Item iso =>
    iftype A <: Item iso^ then consume item else Item(0) end

primitive IsEphemeral
  fun apply[A: Item #any*](): Bool =>
    iftype A <: Item iso^ then true else false end

// Its type argument is only in the type of a method.
class Box[A: Item #any*]
  new create() => None
  fun is_ephemeral(): Bool => IsEphemeral[A]()

// Each reification of a method has its own code, for the other sets too.
primitive IsEphemeralPlain
  fun apply[A: Item #any*](): Bool =>
    iftype A <: Item iso^ then true else false end

// So does the type of a lambda in it.
primitive IsEphemeralInALambda
  fun apply[A: Item #any*](): Bool =>
    {(): Bool => iftype A <: Item iso^ then true else false end}()

class Label[A: Item #any*]

actor Main
  var _passed: I32 = 0

  new create(env: Env) =>
    let me: Main tag = this
    Sink[Item iso]({(item: Item tag) => None}).put(Item(1))
    Sink[Item iso^]({(item: Item iso) => me.got(consume item)}).put(Item(7))
    Sink[Item iso]({(item: Item tag) => None}).put(Item(1))

    let mine: Item ref = Item(5)
    let same: Item tag = mine
    Take[Item iso](same).add(100)
    Take[Item iso^](Item(5)).add(100)
    Take[Item iso](same).add(100)
    check(0, mine.sum() == 5)

    check(1, (not IsEphemeral[Item iso]()) and IsEphemeral[Item iso^]() and
      (not Box[Item iso].is_ephemeral()) and Box[Item iso^].is_ephemeral())

    let label: Any ref = Label[Item iso^]
    let other: Any ref = Label[Item iso]
    check(2, is_label(label) and (not is_label(other)))

    check(4, (not IsEphemeralPlain[Item iso]()) and
      IsEphemeralPlain[Item iso^]())
    check(5, (not IsEphemeralInALambda[Item iso]()) and
      IsEphemeralInALambda[Item iso^]())

  fun is_label(x: Any ref): Bool =>
    match x
    | let _: Label[Item iso^] ref => true
    else false
    end

  fun ref check(bit: U32, ok: Bool) =>
    if ok then
      _passed = _passed or (I32(1) << bit)
      @pony_exitcode(_passed)
    end

  be got(item: Item iso) =>
    item.add(100)
    check(3, item.sum() == 107)
