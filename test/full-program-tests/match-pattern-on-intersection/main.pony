interface NumberEq
  fun box eq(x: U8): Bool
  fun box one() => None

interface TextEq
  fun box eq(x: String): Bool
  fun box two() => None

interface ValNumberEq
  fun val eq(x: U8): Bool
  fun box one() => None

interface TextOrNoneEq
  fun box eq(x: (String | None)): Bool
  fun box one() => None

interface TextOrBytesEq
  fun box eq(x: (String | Array[U8] val)): Bool
  fun box two() => None

interface PairEq
  fun box eq(x: (U8, U8)): Bool
  fun box one() => None

type NumberAndTextEq is (NumberEq box & TextEq box)

class Counter
  var n: U8 = 0

class Other
  var n: U8 = 0

interface CounterEq
  fun box eq(x: Counter ref): Bool
  fun box one() => None

interface OtherEq
  fun box eq(x: Other ref): Bool
  fun box two() => None

class Increment
  new create() => None

  fun box eq(x: (Counter ref | Other ref)): Bool =>
    match x
    | let y: Counter ref => y.n = y.n + 1
    | let y: Other ref => y.n = y.n + 1
    end
    true

  fun box one() => None
  fun box two() => None

class Three
  new create() => None

  fun box eq(x: (U8 | String | None | Array[U8] val | (U8, U8))): Bool =>
    match x
    | let y: U8 => y == 3
    | let y: String => y == "three"
    | (let y: U8, let z: U8) => (y + z) == 3
    | None => false
    | let y: Array[U8] val => y.size() == 3
    end

  fun box one() => None
  fun box two() => None

class Never
  new create() => None
  fun box eq(x: (U8 | String)): Bool => false

primitive Match
  fun number(p: (NumberEq box & TextEq box), v: U8): Bool =>
    match v
    | p => true
    else
      false
    end

  fun only_text_can_be_called(p: (ValNumberEq box & TextEq box), v: String)
    : Bool
  =>
    match v
    | p => true
    else
      false
    end

  fun pointers(p: (TextOrNoneEq box & TextOrBytesEq box), v: String): Bool =>
    match v
    | p => true
    else
      false
    end

  fun pair(p: (PairEq box & TextEq box), v: (U8, U8)): Bool =>
    match v
    | p => true
    else
      false
    end

  fun in_a_tuple(p: (NumberEq box & TextEq box), v: (U8, U8)): Bool =>
    match v
    | (p, 1) => true
    else
      false
    end

  fun in_an_unknown_tuple(p: (NumberEq box & TextEq box), v: Any val): Bool =>
    match v
    | (p, let y: U8) => true
    else
      false
    end

  fun alias(p: NumberAndTextEq, v: U8): Bool =>
    match v
    | p => true
    else
      false
    end

  fun union(p: ((NumberEq box & TextEq box) | Never box), v: U8): Bool =>
    match v
    | p => true
    else
      false
    end

  // The pattern compares what either member takes.
  fun either_takes(p: (CounterEq box & OtherEq box),
    v: (Counter ref | Other ref | None)): Bool
  =>
    match v
    | p => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    show(env, "number", Match.number(Three, 3), Match.number(Three, 4))
    show(env, "only_text_can_be_called",
      Match.only_text_can_be_called(Three, "three"),
      Match.only_text_can_be_called(Three, "four"))
    show(env, "pointers", Match.pointers(Three, "three"),
      Match.pointers(Three, "four"))
    show(env, "pair", Match.pair(Three, (1, 2)), Match.pair(Three, (2, 2)))
    show(env, "in_a_tuple", Match.in_a_tuple(Three, (3, 1)),
      Match.in_a_tuple(Three, (4, 1)))
    show(env, "in_an_unknown_tuple",
      Match.in_an_unknown_tuple(Three, (U8(3), U8(1))),
      Match.in_an_unknown_tuple(Three, (U8(4), U8(1))))
    show(env, "alias", Match.alias(Three, 3), Match.alias(Three, 4))
    show(env, "union", Match.union(Three, 3), Match.union(Never, 3))

    let counter: Counter ref = Counter
    let other: Other ref = Other
    show(env, "either_takes", Match.either_takes(Increment, counter),
      Match.either_takes(Increment, None))
    show(env, "either_takes", Match.either_takes(Increment, other),
      Match.either_takes(Increment, None))
    env.out.print(counter.n.string() + " " + other.n.string())

  fun show(env: Env, name: String, same: Bool, different: Bool) =>
    env.out.print(name + ": " + same.string() + " " + different.string())
