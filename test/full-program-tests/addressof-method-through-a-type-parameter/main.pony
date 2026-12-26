use @call_bare_pointer_to_u8[U8](fn: Pointer[None] tag, x: Any val)
use @call_bare_u8_to_pointer[Any val](fn: Pointer[None] tag, x: U8)
use @call_u8_to_pointer[Any val](self: Any tag, fn: Pointer[None] tag, x: U8)
use @call_bare_u8_to_u64[U64](fn: Pointer[None] tag, x: U8)
use @call_u8_to_u64[U64](self: Any tag, fn: Pointer[None] tag, x: U8)

// C calls the functions with the types that the generic method declares.
//
// The method of I takes a U8 and returns an object, and that of J[B] takes a B
// and returns a U8. The one of an (I & J[B]) takes both and returns a U8. C has
// to get a function that takes an object, also when B is U8.
interface val I
  fun @bare(x: U8): Any val

interface val J[B: Any val]
  fun @bare(x: B): U8

class val Both
  fun @bare(x: Any val): U8 => 41

// The specialization returns a U8. A call on a (Special[A] & I2) returns an
// object, so C has to get a function that returns an object.
trait val Special[A: Any val]
  fun @bare(x: U8): Any val => U16(1)
  fun @bare(x: U8): U8 iftype A <: U8 => 2
  fun box add(x: U8): Any val => U16(3)
  fun box add(x: U8): U8 iftype A <: U8 => 4

interface val I2
  fun @bare(x: U8): Any val
  fun box add(x: U8): Any val

class val Specials[A: Any val] is Special[A]

class val Adds1
  fun @bare(x: U8): U64 => x.u64() + 1
  fun box add(x: U8): U64 => x.u64() + 1

class val Adds2
  fun @bare(x: U8): U64 => x.u64() + 2
  fun box add(x: U8): U64 => x.u64() + 2

trait val Shape
  new val create()
  fun @bare(x: U8): U64
  fun box add(x: U8): U64

class val Square is Shape
  let _size: U64
  new val create() => _size = 40
  fun @bare(x: Any val): U64 => match x | let n: U8 => n.u64() else 0 end
  fun box add(x: Any val): U64 => _size + bare(x)

// Mixed isn't a Same[Mixed], so the type argument for `union` is Plain or
// (Plain | Mixed). The union's methods take a U8 and return an object.
interface val Same[A: Any val]
  fun box same(): A

class val Plain
  fun box same(): Plain => Plain
  fun @bare(x: U8): Any val => U16(5)
  fun box add(x: U8): Any val => U16(6)

class val Mixed
  fun box same(): Plain => Plain
  fun @bare(x: Any val): U8 => match x | let n: U8 => n else 0 end
  fun box add(x: Any val): U8 => bare(x) + 1

// `addressof` can only use the method that takes its type argument, so C has to
// get a function with that method's types.
interface val ToAny
  fun @cast[T: Plain](x: U8): Any val

interface val ToU64
  fun @cast[T: Mixed](x: U8): U64

class val Casts
  fun @cast[T: Any val](x: Any val): U64 =>
    match x | let n: U8 => n.u64() else 0 end

primitive Pass
  fun show(x: Any val): String =>
    match x
    | let s: Stringable val => s.string()
    else
      "no match"
    end

  fun intersection[B: Any val](b: (I & J[B])): String =>
    @call_bare_pointer_to_u8(addressof b.bare, U8(1)).string()

  fun specials[A: Any val](a: (Special[A] & I2)): String =>
    show(@call_bare_u8_to_pointer(addressof a.bare, U8(1))) + " " +
      show(@call_u8_to_pointer(a, addressof a.add, U8(1)))

  // Adds1 and Adds2 have the same signatures.
  fun known_types[A: (Adds1 | Adds2)](a: A): U64 =>
    @call_bare_u8_to_u64(addressof a.bare, U8(10)) +
      (@call_u8_to_u64(a, addressof a.add, U8(10)) * 100)

  fun union[A: (Same[A] & (Plain | Mixed))](a: A): String =>
    show(@call_bare_u8_to_pointer(addressof a.bare, U8(7))) + " " +
      show(@call_u8_to_pointer(a, addressof a.add, U8(7)))

  // Square's own methods take an object. The function that C gets for a Shape
  // takes a U8, and so does the one of the partial application.
  fun through_a_trait[A: Shape](a: A): U64 =>
    let shape: Shape = a
    @call_u8_to_u64(shape, addressof shape.add, U8(2)) +
      (@call_bare_u8_to_u64(addressof shape.bare, U8(3)) * 100)

  fun type_arguments(x: (ToAny & ToU64), y: (ToU64 & ToAny)): String =>
    show(@call_bare_u8_to_pointer(addressof x.cast[Plain], U8(1))) + " " +
      @call_bare_u8_to_u64(addressof x.cast[Mixed], U8(2)).string() + " " +
      show(@call_bare_u8_to_pointer(addressof y.cast[Plain], U8(3))) + " " +
      @call_bare_u8_to_u64(addressof y.cast[Mixed], U8(4)).string()

  fun partial_application[A: Shape](): U64 =>
    @call_bare_u8_to_u64(A~bare(), U8(4))

actor Main
  new create(env: Env) =>
    env.out.print(Pass.intersection[String](Both))
    env.out.print(Pass.intersection[U8](Both))
    env.out.print(Pass.specials[U16](Specials[U16]))
    env.out.print(Pass.specials[U8](Specials[U8]))
    env.out.print(Pass.known_types[Adds1](Adds1).string())
    env.out.print(Pass.known_types[Adds2](Adds2).string())
    env.out.print(Pass.union[Plain](Plain))
    env.out.print(Pass.union[(Plain | Mixed)](Plain))
    env.out.print(Pass.union[(Plain | Mixed)](Mixed))
    env.out.print(Pass.through_a_trait[Square](Square).string())
    env.out.print(Pass.partial_application[Square]().string())
    env.out.print(Pass.type_arguments(Casts, Casts))
