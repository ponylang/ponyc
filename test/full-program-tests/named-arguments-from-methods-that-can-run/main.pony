// Each call passes arguments by name on a type whose methods don't all have the
// names in the same places. The call can only run a method that has them where
// the class does. The arguments are evaluated in the order that the call writes
// them.

class Note

interface AnyText
  fun put[T: Stringable val](value: T, width: U32, height: U32): U32
interface Numbers
  fun put[T: Real[T] val](value: T, height: U32, width: U32): U32

class Generic
  fun put[T: Any val](value: T, width: U32, height: U32): U32 =>
    (width * 10) + height

interface TextOnly
  fun put(value: String, width: U32, height: U32): U32
interface ByteOnly
  fun put(value: U8, height: U32, width: U32): U32

class Either
  fun put(value: (String | U8), width: U32, height: U32): U32 =>
    (width * 10) + height

interface TextApply
  fun apply(value: String, width: U32, height: U32): U32
interface ByteApply
  fun apply(value: U8, height: U32, width: U32): U32

class EitherApply
  fun apply(value: (String | U8), width: U32, height: U32): U32 =>
    (width * 10) + height

interface DefaultText
  fun put[T: Stringable val = String](value: T, width: U32, height: U32): U32
interface AnyCapText
  fun put[T: Stringable box](value: T, width: U32, height: U32): U32

class AnyCap
  fun put[T: Any #read](value: T, width: U32, height: U32): U32 =>
    (width * 10) + height

interface Reads
  fun box put(width: U32, height: U32, note: Note box): U32
  fun reads() => None
interface Writes
  fun ref put(height: U32, width: U32, note: Note box): U32
  fun writes() => None

class Board
  fun box put(width: U32, height: U32, note: Note box): U32 =>
    (width * 10) + height
  fun reads() => None
  fun writes() => None

interface Sized
  fun put(width: U32, height: U32): U32
  fun sized() => None
interface Tall
  fun put(height: U32, width: U32): U32
  fun tall() => None
interface Plain
  fun put(width: U32, height: U32): U32

class val Box is Plain
  fun put(width: U32, height: U32): U32 => (width * 10) + height

primitive Narrowed
  fun by_iftype[A: ((Sized ref & Tall ref) | Plain val)](x: A): U32 =>
    iftype A <: Any val then x.put(where height = 2, width = 1) else 0 end

  fun by_guard[A: ((Sized ref & Tall ref) | Plain val)](x: A): U32 => 0
  fun by_guard[A: ((Sized ref & Tall ref) | Plain val)](x: A): U32
    iftype A <: Any val
  =>
    x.put(where height = 2, width = 1)

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let generic: (AnyText & Numbers) = Generic
    show("inferred", generic.put("hi" where width = one(), height = two()))
    show("inferred, swapped",
      generic.put("hi" where height = two(), width = one()))
    let partial = generic~put("hi")
    show("partial", partial(where height = two(), width = one()))

    let either: (TextOnly & ByteOnly) = Either
    show("argument type", either.put("hi" where height = two(), width = one()))
    let callable: (TextApply & ByteApply) = EitherApply
    show("apply", callable("hi" where height = two(), width = one()))
    let default: (DefaultText & Numbers) = Generic
    show("default", default.put("hi" where height = two(), width = one()))
    let any_cap: (AnyCapText & Numbers) = AnyCap
    show("capability", any_cap.put("hi" where height = two(), width = one()))

    let board: (Reads trn & Writes trn) = recover trn Board end
    let note: Note ref = Note
    show("not sendable",
      board.put(where width = one(), height = two(), note = note))
    show("not sendable, swapped",
      board.put(where note = note, height = two(), width = one()))
    let bound = board~put(where note = note)
    show("bound", bound(where height = two(), width = one()))

    show("iftype", Narrowed.by_iftype[Box](Box))
    show("guard", Narrowed.by_guard[Box](Box))

  fun one(): U32 =>
    _env.out.print("one")
    1

  fun two(): U32 =>
    _env.out.print("two")
    2

  fun show(what: String, result: U32) =>
    _env.out.print(what + ": " + result.string())
