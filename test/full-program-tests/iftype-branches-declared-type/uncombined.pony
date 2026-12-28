// Calls on unions whose members take types that can't be combined into one
// type. Each branch of the `iftype` fits what each member takes, but the
// branches have no valid type together. The cases share their types, because
// the branch that isn't taken is what must not be reached.

trait val Named
  fun num(): U8

primitive Seven is Named
  fun num(): U8 => 7

primitive Nine is Named
  fun num(): U8 => 9

primitive Five is Named
  fun num(): U8 => 5

interface val ReadsVal
  fun read(): U8

interface ref BumpsRef
  fun ref bump(): U8

// The branch that isn't taken can't be compiled for a type argument such as U8,
// which has no `num`.
class NamedBox[X: Named val]
  let _x: X

  new create(x: X) => _x = x

  fun read(): U8 => _x.num() + 1

  fun twice(): U8 => _x.num() * 2

  fun ref bump(): U8 => _x.num() + 2

  fun value(): X => _x

class PlainBox
  fun read(): U8 => 30

  fun twice(): U8 => 60

  fun ref bump(): U8 => 40

  fun value(): Named val => Five

interface val GivesNamed
  fun value(): Named val

interface ref BumpsNamed
  fun ref bump(): U8

  fun value(): Named val

interface val TakesVal
  fun take(x: ReadsVal val): U8

  fun update(n: U8, value: ReadsVal val): U8

  fun give(x: GivesNamed val): U8

interface val TakesRef
  fun take(x: BumpsRef ref): U8

  fun update(n: U8, value: BumpsRef ref): U8

  fun give(x: BumpsNamed ref): U8

primitive IsTakesVal is TakesVal
  fun take(x: ReadsVal val): U8 => x.read()

  fun update(n: U8, value: ReadsVal val): U8 => n + value.read()

  fun give(x: GivesNamed val): U8 => x.value().num() + 10

primitive IsTakesRef is TakesRef
  fun take(x: BumpsRef ref): U8 => x.bump()

  fun update(n: U8, value: BumpsRef ref): U8 => n + value.bump()

  fun give(x: BumpsNamed ref): U8 => x.value().num() + 20

interface val TakesValPointer
  fun @take(x: Pointer[None] val): U8

interface val TakesRefPointer
  fun @take(x: Pointer[None] ref): U8

primitive IsTakesValPointer is TakesValPointer
  fun @take(x: Pointer[None] val): U8 => if x.is_null() then 1 else 2 end

primitive IsTakesRefPointer is TakesRefPointer
  fun @take(x: Pointer[None] ref): U8 => if x.is_null() then 3 else 4 end

interface val ReadsToo
  fun twice(): U8

interface val TakesEither[T: Any val]
  fun either(x: (T | ReadsVal val)): U8

interface val TakesEitherToo[T: Any val]
  fun either(x: (T | ReadsToo val)): U8

primitive IsTakesEither[T: Any val] is TakesEither[T]
  fun either(x: (T | ReadsVal val)): U8 =>
    match x | let r: ReadsVal => r.read() else 0 end

primitive IsTakesEitherToo[T: Any val] is TakesEitherToo[T]
  fun either(x: (T | ReadsToo val)): U8 =>
    match x | let r: ReadsToo => r.twice() else 0 end

primitive Uncombined[A: Any val, B: Any val]
  fun flat(r: (TakesVal | TakesRef), a: A): U8 =>
    r.take(iftype A <: Named val then
      recover NamedBox[A](a) end
    else
      recover PlainBox end
    end)

  fun named(r: (TakesVal | TakesRef), a: A): U8 =>
    r.take(where x = iftype A <: Named val then
      recover NamedBox[A](a) end
    else
      recover PlainBox end
    end)

  fun update_sugar(r: (TakesVal | TakesRef), a: A): U8 =>
    r(100) = iftype A <: Named val then
      recover NamedBox[A](a) end
    else
      recover PlainBox end
    end

  fun sequence(r: (TakesVal | TakesRef), a: A): Bool =>
    var side: U8 = 0
    let result = r .> take((side = 1; iftype A <: Named val then
      recover NamedBox[A](a) end
    else
      recover PlainBox end
    end))
    (result is r) and (side == 1)

  fun jump(r: (TakesVal | TakesRef), a: A): U8 ? =>
    r.take(iftype A <: Named val then
      recover NamedBox[A](a) end
    elseif B <: U16 then
      error
    else
      recover PlainBox end
    end)

  // The result of `value` fits only with the inner condition.
  fun nested(r: (TakesVal | TakesRef), a: A, b: B): U8 =>
    r.give(iftype A <: Named val then
      iftype B <: Named val then
        recover NamedBox[B](b) end
      else
        recover NamedBox[A](a) end
      end
    else
      recover PlainBox end
    end)

  // `Seven` is a B only with the inner condition.
  fun nested_member(r: (TakesEither[B] | TakesEitherToo[B]), a: A): U8 =>
    r.either(iftype A <: Named val then
      iftype B <: Seven then Seven else recover val NamedBox[A](a) end end
    else
      recover val PlainBox end
    end)

  fun pointers(
    r: (TakesValPointer | TakesRefPointer),
    p: Pointer[U8] iso,
    q: Pointer[U16] iso,
    s: Pointer[U32] iso)
    : U8
  =>
    r.take(iftype A <: Named val then
      iftype B <: Named val then consume p else consume q end
    else
      consume s
    end)

  fun bare_lambdas(r: (TakesValPointer | TakesRefPointer)): U8 =>
    r.take(iftype A <: Named val then
      @{(x: U8): U8 => x}
    else
      @{(x: U16): U16 => x}
    end)

// The types that the members of these receivers take can't be combined when the
// compiler types the first argument, but they can when it checks the call. By
// then it has ruled out a member of the receiver, or the type argument `U16` in
// a parameter's type.

class Token
  new ref create() => None

interface SettledVal
  fun tag take(x: ReadsVal val, y: Token ref): U8

interface SettledT[T: Any val]
  fun ref take(x: T, y: Token ref): U8

interface SettledToo
  fun tag take(x: ReadsToo val, y: Token ref): U8

class IsSettledVal[T: Any val] is (SettledVal & SettledT[T])
  new iso create() => None

  fun tag take(x: (ReadsVal val | T), y: Token ref): U8 =>
    match x | let r: ReadsVal => r.read() else 0 end

class IsSettledToo is SettledToo
  new iso create() => None

  fun tag take(x: ReadsToo val, y: Token ref): U8 => x.twice()

interface val GenericVal
  fun take[X: Any val](x: ReadsVal val, y: X): U8

interface val GenericEither
  fun take[X: Any val](x: (X | ReadsToo val), y: X): U8

primitive IsGenericVal is GenericVal
  fun take[X: Any val](x: ReadsVal val, y: X): U8 => x.read()

primitive IsGenericEither is GenericEither
  fun take[X: Any val](x: (X | ReadsToo val), y: X): U8 =>
    match x | let r: ReadsToo => r.twice() else 0 end

primitive Settled[A: Any val, T: Any val]
  fun call(
    r: ((SettledVal iso & SettledT[T] iso) | SettledToo iso),
    a: A)
    : U8
  =>
    r.take(iftype A <: Named val then
      recover val NamedBox[A](a) end
    else
      recover val PlainBox end
    end, Token)

  fun partial(
    r: ((SettledVal iso & SettledT[T] iso) | SettledToo iso),
    a: A)
    : U8
  =>
    r~take(iftype A <: Named val then
      recover val NamedBox[A](a) end
    else
      recover val PlainBox end
    end, Token)()

  fun type_arguments(r: (GenericVal | GenericEither), a: A): U8 =>
    r.take[U16](iftype A <: Named val then
      recover val NamedBox[A](a) end
    else
      recover val PlainBox end
    end, U16(1))

// Only the inner `iftype` has the branch that U8 as `B` can't be used for.
primitive SettledNested[A: Any val, B: Any val, T: Any val]
  fun call(
    r: ((SettledVal iso & SettledT[T] iso) | SettledToo iso),
    a: A,
    b: B)
    : U8
  =>
    r.take(iftype A <: Named val then
      recover val NamedBox[A](a) end
    elseif B <: Named val then
      recover val NamedBox[B](b) end
    else
      recover val PlainBox end
    end, Token)

  fun call_then(
    r: ((SettledVal iso & SettledT[T] iso) | SettledToo iso),
    a: A,
    b: B)
    : U8
  =>
    r.take(iftype A <: Named val then
      iftype B <: Named val then
        recover val NamedBox[B](b) end
      else
        recover val NamedBox[A](a) end
      end
    else
      recover val PlainBox end
    end, Token)

  fun partial(
    r: ((SettledVal iso & SettledT[T] iso) | SettledToo iso),
    a: A,
    b: B)
    : U8
  =>
    r~take(iftype A <: Named val then
      recover val NamedBox[A](a) end
    elseif B <: Named val then
      recover val NamedBox[B](b) end
    else
      recover val PlainBox end
    end, Token)()

  fun type_arguments(r: (GenericVal | GenericEither), a: A, b: B): U8 =>
    r.take[U16](iftype A <: Named val then
      recover val NamedBox[A](a) end
    elseif B <: Named val then
      recover val NamedBox[B](b) end
    else
      recover val PlainBox end
    end, U16(1))

primitive UncombinedTests
  fun apply(out: OutStream) =>
    let v = IsTakesVal
    let r = IsTakesRef

    _print(out, "flat", [
      Uncombined[Seven, U8].flat(v, Seven)
      Uncombined[Seven, U8].flat(r, Seven)
      Uncombined[U8, U8].flat(v, 1)
      Uncombined[U8, U8].flat(r, 1)
    ])

    _print(out, "named", [
      Uncombined[Seven, U8].named(v, Seven)
      Uncombined[U8, U8].named(r, 1)
    ])

    _print(out, "update", [
      Uncombined[Seven, U8].update_sugar(v, Seven)
      Uncombined[U8, U8].update_sugar(r, 1)
    ])

    out.print("uncombined sequence " +
      Uncombined[Seven, U8].sequence(v, Seven).string() + " " +
      Uncombined[U8, U8].sequence(r, 1).string())

    _print(out, "jump", [
      try Uncombined[Seven, U16].jump(r, Seven)? else 0 end
      try Uncombined[U8, U16].jump(r, 1)? else 0 end
      try Uncombined[U8, U8].jump(v, 1)? else 0 end
    ])

    _print(out, "nested", [
      Uncombined[Seven, Nine].nested(v, Seven, Nine)
      Uncombined[Seven, U8].nested(r, Seven, 1)
      Uncombined[U8, Nine].nested(r, 1, Nine)
    ])

    _print(out, "nested member", [
      Uncombined[Seven, Seven].nested_member(IsTakesEither[Seven], Seven)
      Uncombined[Seven, U8].nested_member(IsTakesEither[U8], Seven)
      Uncombined[U8, U8].nested_member(IsTakesEitherToo[U8], 1)
    ])

    _print(out, "pointers", [
      Uncombined[Seven, Seven].pointers(
        IsTakesValPointer,
        recover Pointer[U8] end,
        recover Pointer[U16] end,
        recover Pointer[U32] end)
      Uncombined[Seven, U8].pointers(
        IsTakesRefPointer,
        recover Pointer[U8] end,
        recover Pointer[U16] end,
        recover Pointer[U32] end)
      Uncombined[U8, Seven].pointers(
        IsTakesRefPointer,
        recover Pointer[U8] end,
        recover Pointer[U16] end,
        recover Pointer[U32] end)
    ])

    _print(out, "bare lambdas", [
      Uncombined[Seven, U8].bare_lambdas(IsTakesValPointer)
      Uncombined[U8, U8].bare_lambdas(IsTakesRefPointer)
    ])

    _print(out, "settled", [
      Settled[Seven, U8].call(IsSettledVal[U8], Seven)
      Settled[U8, U8].call(IsSettledVal[U8], 1)
      Settled[Seven, U8].call(IsSettledToo, Seven)
      Settled[U8, U8].call(IsSettledToo, 1)
    ])

    _print(out, "settled partial", [
      Settled[Seven, U8].partial(IsSettledVal[U8], Seven)
      Settled[U8, U8].partial(IsSettledVal[U8], 1)
      Settled[Seven, U8].partial(IsSettledToo, Seven)
      Settled[U8, U8].partial(IsSettledToo, 1)
    ])

    _print(out, "settled type arguments", [
      Settled[Seven, U8].type_arguments(IsGenericEither, Seven)
      Settled[U8, U8].type_arguments(IsGenericVal, 1)
    ])

    _print(out, "settled nested", [
      SettledNested[Seven, U8, U8].call(IsSettledVal[U8], Seven, 1)
      SettledNested[U8, Nine, U8].call(IsSettledVal[U8], 1, Nine)
      SettledNested[U8, U8, U8].call(IsSettledVal[U8], 1, 1)
    ])

    _print(out, "settled nested then", [
      SettledNested[Seven, Nine, U8].call_then(IsSettledVal[U8], Seven, Nine)
      SettledNested[Seven, U8, U8].call_then(IsSettledVal[U8], Seven, 1)
      SettledNested[U8, U8, U8].call_then(IsSettledVal[U8], 1, 1)
    ])

    _print(out, "settled nested partial", [
      SettledNested[Seven, U8, U8].partial(IsSettledVal[U8], Seven, 1)
      SettledNested[U8, Nine, U8].partial(IsSettledVal[U8], 1, Nine)
      SettledNested[U8, U8, U8].partial(IsSettledVal[U8], 1, 1)
    ])

    _print(out, "settled nested type arguments", [
      SettledNested[Seven, U8, U8].type_arguments(IsGenericVal, Seven, 1)
      SettledNested[U8, Nine, U8].type_arguments(IsGenericVal, 1, Nine)
      SettledNested[U8, U8, U8].type_arguments(IsGenericVal, 1, 1)
    ])

  fun _print(out: OutStream, name: String, values: Array[U8]) =>
    out.print("uncombined " + name + " " + " ".join(values.values()))
