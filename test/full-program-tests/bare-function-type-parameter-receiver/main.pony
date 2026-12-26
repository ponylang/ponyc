trait val Shape
  new val create()
  fun @sides(): U64 => 0
  fun @scale(x: U8): (U64 | None) => None
  fun @same[X: Any val](x: X): X => x
  fun @apply(x: U64): U64 => x
  fun @add(x: U64): U64 => x
  fun @update(i: U64, value: U64): U64 => i + value
  fun @offset(x: U64 = 5): U64 => x

class val Triangle is Shape
  new val create() => None
  fun @sides(): U64 => 3
  fun @scale(x: (U8 | U16)): U64 =>
    match x
    | let n: U8 => n.u64() * 3
    | let n: U16 => n.u64() * 300
    end
  fun @offset(x: U64 = 6): U64 => x + 10

class val Square is Shape
  new val create() => None
  fun @sides(): U64 => 4
  fun @scale(x: U8): None => None
  fun @apply(x: U64): U64 => x + 40
  fun @add(x: U64): U64 => x + 400

class val Plain is Shape
  new val create() => None

class Counter
  var count: U64 = 0

type Id[X: Any val] is X

class Holder[A: Shape]
  let _a: A = A.create()
  let _id: Id[A] = A.create()

  fun fields(): U64 =>
    let f = _a~sides()
    let g = _id~sides()
    (f() * 10) + g()

primitive Calls[A: Shape]
  fun direct(): U64 => A.sides()

  fun of_type(): U64 =>
    let f = A~sides()
    f()

  fun of_value(a: A): U64 =>
    let f = a~sides()
    f()

  fun in_lambda(): U64 => {(): U64 => A.sides()}()

  fun scale_direct(): U64 => _number(A.scale(2))

  fun scale_partial(): U64 =>
    let f = A~scale()
    _number(f(2))

  fun scale_partial_value(a: A): U64 =>
    let f = a~scale()
    _number(f(2))

  fun generic(): U64 =>
    let f = A~same[U64]()
    f(6) + A.same[U64](1)

  fun sugar_apply(): U64 => A(2)

  fun sugar_add(): U64 => A + 2

  fun sugar_update(): U64 => A(3) = 4

  fun default_argument(): U64 =>
    A.offset()

  // The lambda has a copy of Shape's default argument (ponylang/ponyc#4088).
  fun default_argument_partial(): U64 =>
    let f = A~offset()
    f()

  fun nested[B: A](): U64 =>
    let f = B~sides()
    (f() * 10) + B.sides()

  fun in_iftype(a: A): U64 =>
    iftype A <: Triangle then
      // `f` takes only a U8, like the `scale` that A has outside the iftype.
      // `g` takes a U16 too, like Triangle's.
      let f = A~scale()
      let g = a~scale()
      _number(f(1)) + g(U16(1))
    else
      0
    end

  fun evaluated_once(a: A): U64 =>
    let counter: Counter = Counter
    let f = _count(counter, a)~sides()
    f()
    f()
    counter.count

  fun _count(counter: Counter, a: A): A =>
    counter.count = counter.count + 1
    a

  fun _number(x: (U64 | None)): U64 =>
    match x
    | let n: U64 => n
    | None => 99
    end

actor Main
  let _env: Env
  var _check: I32 = 0

  new create(env: Env) =>
    _env = env
    // The exit code is the number of the last check that fails.
    check[Triangle](Triangle, 3, 6, 2, 2, 303, 16, 15)
    check[Square](Square, 4, 99, 42, 402, 0, 5, 5)
    check[Plain](Plain, 0, 99, 2, 2, 0, 5, 5)

  fun ref check[A: Shape](a: A, sides: U64, scaled: U64, applied: U64,
    added: U64, in_iftype: U64, offset: U64, offset_partial: U64)
  =>
    expect(sides, Calls[A].direct())
    expect(sides, Calls[A].of_type())
    expect(sides, Calls[A].of_value(a))
    expect(sides, Calls[A].in_lambda())
    expect(sides * 11, Calls[A].nested[A]())
    expect(sides * 11, Holder[A].fields())
    expect(scaled, Calls[A].scale_direct())
    expect(scaled, Calls[A].scale_partial())
    expect(scaled, Calls[A].scale_partial_value(a))
    expect(7, Calls[A].generic())
    expect(applied, Calls[A].sugar_apply())
    expect(added, Calls[A].sugar_add())
    expect(in_iftype, Calls[A].in_iftype(a))
    expect(1, Calls[A].evaluated_once(a))
    expect(7, Calls[A].sugar_update())
    expect(offset, Calls[A].default_argument())
    expect(offset_partial, Calls[A].default_argument_partial())

  fun ref expect(expected: U64, actual: U64) =>
    _check = _check + 1
    if (expected != actual) then
      _env.out.print("check " + _check.string() + ": expected "
        + expected.string() + ", got " + actual.string())
      _env.exitcode(_check)
    end
