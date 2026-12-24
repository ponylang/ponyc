use @call_alias[F64](x: F64)
use @call_alias_argument[U32](x: U32)
use @call_none[U8](x: U8)
use @call_viewpoint[U64](b: Box[U64] val)
use @call_alias_of_alias[U32](b: Box[U32] val)
use @call_same[U8](b: Box[U64] val, x: U64)
use @call_guard[U64]()
use @call_this_guard[U64](h: Holder[Cell[Item box] ref])
use @call_this_guard_fails[Any val](h: Holder[Cell[Item ref] ref])
use @call_tag_class[U64](k: Keeper[U64] ref)
use @pony_exitcode[None](code: I32)

type Real8 is F64
type Same[A] is A
type Pair is (U8, U8)
type Nothing is None
type Callback is @{(U8): U8}

// C calls these methods through the header. The compiler for the shim reports
// an error if the header has a type that C can't use, and the linker reports
// one if ponyc exports a method that the shim defines. The exit code is 1 if
// every check passes. Otherwise, it's the number of a failed check.
primitive \c_api\ Types
  fun alias_result(x: Real8): Real8 => x + 1
  fun alias_argument(x: Same[U32]): Same[U32] => x + 1
  fun none(x: None, y: U8, z: Nothing): Nothing => None
  fun before_none(x: U8, y: None): U8 => x + 1
  fun after_none(x: None, y: U8): U8 => y + 1
  fun takes_pair(x: Pair): U8 => x._1
  fun gives_pair(): Pair => (1, 2)
  fun takes_pair_second(x: U8, y: Pair): U8 => x
  fun takes_callback(x: Callback): U8 => 1
  fun gives_callback(): Callback => @{(x: U8): U8 => x}

class Box[A: Any val]
  let _value: A

  new val create(value: A) => _value = value
  fun get(): this->A => _value
  fun count(): USize => 1
  fun same(x: (A | U64)): U8 =>
    match x
    | let n: U64 => n.u8() + 8
    else 0
    end

type \c_api\ Boxed is Box[U64]
type \c_api\ BoxedPair is Box[(U8, U8)]

type Middle[A: Any val] is Box[A]
type \c_api\ BoxedTwice is Middle[U32]

primitive Pick[A: Any val, B: Any val]
  fun get(): Any val => None
  fun get(): U64 iftype A <: Array[B] val => 42

type \c_api\ Picked is Pick[Array[U8] val, U8]

interface val First
  fun number(a: U8): U8

interface val Second
  fun number(b: U8): U8

// `First` and `Second` are equivalent, so the union is one tuple type.
primitive Either[A: Any val]
  fun get(x: (A | (First, U8))): U8 => 1

type \c_api\ EitherPair is Either[(Second, U8)]

// A condition with `this` in it. For a class, ponyc exports the version for a
// `box` receiver.
class Item
class Cell[A]

class Holder[A]
  fun get(): Any val => None
  fun get(): U64 iftype A <: Cell[this->Item ref] ref => 43

type \c_api\ HolderOfBox is Holder[Cell[Item box] ref]
type \c_api\ HolderOfRef is Holder[Cell[Item ref] ref]

// The default capability is `tag`, and `this->A` gives no type for a `tag`
// receiver.
class tag Keeper[A: Any val]
  let _value: A

  new ref create(value: A) => _value = value
  fun get(): this->A => _value

type \c_api\ Kept is Keeper[U64]

actor Main
  var _result: I32 = 1

  new create(env: Env) =>
    let b = Box[U64](7)
    BoxedPair((1, 2)).get()
    let of_box: Holder[Cell[Item box] ref] = Holder[Cell[Item box] ref]
    let of_ref: Holder[Cell[Item ref] ref] = Holder[Cell[Item ref] ref]
    let keeper = Keeper[U64](7)

    check(2, @call_alias(1.5) == 2.5)
    check(3, @call_alias_argument(2) == 3)
    check(4, @call_none(4) == 6)
    check(5, @call_viewpoint(b) == 7)
    check(6, @call_alias_of_alias(Box[U32](8)) == 8)
    check(7, @call_guard() == 42)
    check(8, @call_this_guard(of_box) == 43)
    check(9, @call_this_guard_fails(of_ref) is None)
    check(10, @call_tag_class(keeper) == 7)
    check(11, @call_same(b, 1) == 9)
    @pony_exitcode(_result)

  fun ref check(number: I32, passed: Bool) =>
    if not passed then _result = number end
