// A union of one machine word is stored as the word, but a match still depends
// on the capabilities of the union's members. A match that the type checker
// accepts has to accept the value. Without an `else`, a match that wrongly
// rejects it would run into code that can't be reached.

type OrTag[A] is (A | U8 tag)
type OpaqueWord is OrTag[U8 tag]

primitive Generic
  fun apply[A: Any #read](value: U8 box): U8 =>
    match value
    | let n: (A | U8 box) => 1
    end

primitive Unconstrained
  // The type checker can't tell if A fits, so the capability decides at run
  // time. Nothing can be read through a `tag`.
  fun apply[A](value: A): Bool =>
    let opaque = consume tag value
    match consume opaque
    | let n: U8 box => true
    else false
    end

// The method of an intersection has the narrower result of its members'
// methods, and the match uses that type.
trait Wide[A]
  fun number(): (A | None)

trait Narrow[A]
  fun number(): (A | String)

class Both is (Wide[OpaqueWord] & Narrow[OpaqueWord])
  fun number(): OpaqueWord => U8(5)

primitive Combined
  fun apply[A](both: (Wide[A] & Narrow[A])): Bool =>
    match both.number()
    | let n: U8 box => true
    else false
    end

class C

actor Main
  new create(env: Env) =>
    let word: U8 = 5
    let any: Any val = word
    let either: (U8 val | U8 ref) = word

    let from_word =
      match word
      | let n: (U8 ref | U8 val) => n.u32()
      end
    let from_union =
      match either
      | let n: (U8 ref | U8 val) => n.u32()
      end
    let from_any =
      match any
      | let n: (U8 ref | U8 val) => n.u32()
      else 0
      end
    let from_tuple =
      match (any, word)
      | (let n: (U8 ref | U8 val), let m: U8) => n.u32()
      else 0
      end
    let from_as = try (any as (U8 ref | U8 val)).u32() else 0 end

    let instance: (C ref | U8 ref) = C
    let from_object =
      match instance
      | let a: Any ref => true
      end
    let unique: (C iso | U8 iso) = recover iso C end
    let from_unique =
      match consume unique
      | let a: Any iso => true
      end

    // A method call on such a union
    let receiver: (U8 ref | U8 val) = word

    if (from_word == 5) and (from_union == 5) and (from_any == 5) and
      (from_tuple == 5) and (from_as == 5) and (Generic[U8](5) == 1) and
      from_object and from_unique and not Unconstrained[U8](5) and
      not Combined[OpaqueWord](Both) and
      (receiver.string() == "5")
    then
      env.exitcode(1)
    end
