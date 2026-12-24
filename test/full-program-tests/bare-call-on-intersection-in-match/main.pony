// A bare call on an intersection has the narrower result of the members'
// methods, and a match uses that type with the capability that the method
// declares. The call has a method of its own when the argument doesn't fit each
// member's parameter, as with `None` here. Otherwise it uses the intersection's
// method.

type OrTag[A] is (A | U8 tag)
type OpaqueWord is OrTag[U8 tag]

interface Word[A]
  fun @number(a: U32): A

interface OrNone[A]
  fun @number(a: (U32 | None)): (A | None)

class Opaque
  new create() => None
  fun @number(a: (U32 | None)): OpaqueWord => U8(5)

class Readable
  new create() => None
  fun @number(a: (U32 | None)): U8 => 5

primitive Check
  fun as_box[A, X: OrNone[A] ref](x: X): (Bool, Bool) =>
    (match x.number(None) | let n: U8 box => true else false end,
      match x.number(1) | let n: U8 box => true else false end)

  fun as_val[A, X: OrNone[A] ref](x: X): (Bool, Bool) =>
    (match x.number(None) | let n: U8 => true else false end,
      match x.number(1) | let n: U8 => true else false end)

actor Main
  new create(env: Env) =>
    // Nothing can be read through a `tag`.
    (let a, let b) =
      Check.as_box[OpaqueWord, (Word[OpaqueWord] & OrNone[OpaqueWord])](Opaque)

    (let c, let d) = Check.as_val[U8 box, (Word[U8] & OrNone[U8 box])](Readable)

    if not a and not b and c and d then
      env.exitcode(1)
    end
