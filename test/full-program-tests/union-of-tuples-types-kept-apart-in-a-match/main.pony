// A union of tuples is only the same type at run time as a tuple that the type
// checker treats as equivalent to it. So a match finds a Box[Narrow] as a
// Box[Elements] and a Box[Wide] as a Box[(Any val, U32)], and it has to keep
// all other boxes here apart, also if they store their value in the same way.

class val One
  new val create() => None

class val Two
  new val create() => None

class Box[A: Any val]
  let a: A
  new create(a': A) => a = a'

// Each tuple in Members is in Elements, but not the other way around. Members
// is stored as a pointer, and Elements in place.
type Members is ((One, U32) | (Two, U32))
type Elements is ((One | Two), U32)

// Stored in place as (Any val, U32).
type Wide is ((One, U32) | (Any val, U32))

// Stored in place too, but the widest tuple is another one.
type Narrow is ((One, U32) | ((One | Two), U32))

primitive Which
  fun apply(x: Any box): String =>
    let members = match x | let b: Box[Members] box => "Members " else "" end
    let elements = match x | let b: Box[Elements] box => "Elements " else "" end
    let wide = match x | let b: Box[Wide] box => "Wide " else "" end
    let narrow = match x | let b: Box[Narrow] box => "Narrow " else "" end
    let any = match x | let b: Box[(Any val, U32)] box => "Any " else "" end
    let one = match x | let b: Box[(One, U32)] box => "One " else "" end
    let size =
      match x | let b: Box[(One, U32, U32)] box => "Size " else "" end
    members + elements + wide + narrow + any + one + size + "."

actor Main
  new create(env: Env) =>
    env.out.print(Which(Box[Members]((One, 1))))
    env.out.print(Which(Box[Elements]((One, 1))))
    env.out.print(Which(Box[Wide]((One, 1))))
    env.out.print(Which(Box[Narrow]((One, 1))))
    env.out.print(Which(Box[(Any val, U32)]((One, 1))))
    env.out.print(Which(Box[(One, U32)]((One, 1))))
    env.out.print(Which(Box[(One, U32, U32)]((One, 1, 1))))
