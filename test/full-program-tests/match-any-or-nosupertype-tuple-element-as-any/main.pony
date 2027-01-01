// An element that is an Any or an S can hold an S, whose type isn't an Any.
// Here an S is only ever a member of a union in a tuple, not an element by
// itself.
class \nosupertype\ val NoSup
  let s: String
  new val create(s': String) => s = s'

type S is ((U64 | NoSup), Bool)
type AnyOrS is (Any val | S)
type AnyBoxOrS is (Any box | S | NoSup)
type Pairs is ((Any val, Bool) | (AnyOrS, String))

type Byte is (U8 | NoSup)
type FirstElement is ((Byte, U8) | U16 | (U32, U32))
type AnyPair is ((Any val, Any val) | None)

primitive Show
  fun apply(x: Any box): String =>
    match x
    | let u: U64 box => u.string()
    | let u: U8 box => u.string()
    | let u: U16 box => u.string()
    | let u: U32 box => u.string()
    | let b: Bool box => b.string()
    | let s: String box => s.string()
    | (let a: Any box, let b: Any box) => "(" + Show(a) + "," + Show(b) + ")"
    else
      "?"
    end

primitive Match
  fun any_val(x: (AnyOrS, U8)): String =>
    match \exhaustive\ x
    | let a: Any val => "any " + Show(a)
    | ((let n: NoSup, _), _) => "nosup " + n.s
    end

  fun any_box(x: (AnyBoxOrS, U8)): String =>
    match \exhaustive\ x
    | let a: Any box => "any " + Show(a)
    | ((let n: NoSup, _), _) => "first " + n.s
    | (let n: NoSup, _) => "second " + n.s
    end

  fun pairs(x: (Pairs, U8)): String =>
    match \exhaustive\ x
    | let a: Any val => "any " + Show(a)
    | (((let n: NoSup, _), _), _) => "nosup " + n.s
    end

  fun boxed(x: ((AnyOrS, U8) | None)): String =>
    match x
    | (let a: Any val, _) => "element " + Show(a)
    else
      "else"
    end

  // The first element of `x` can be stored in place or as an object. It has to
  // become an Any in both cases, and also when it's a (Byte, U8), whose type
  // isn't an Any.
  fun in_place(x: ((FirstElement, Byte) | None)): String =>
    match x
    | let pair: AnyPair =>
      match pair
      | (let a: Any val, _) => "first " + Show(a)
      else
        "none"
      end
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    let number: S = (7, true)
    let nosup: S = (NoSup("n"), true)

    for s in [number; nosup].values() do
      let any_or_s: AnyOrS = s
      env.out.print(Match.any_val((any_or_s, 2)))
      env.out.print(Match.boxed((any_or_s, 2)))
      let any_box_or_s: AnyBoxOrS = s
      env.out.print(Match.any_box((any_box_or_s, 2)))
      let pairs: Pairs = (any_or_s, "x")
      env.out.print(Match.pairs((pairs, 2)))
    end

    let text: AnyOrS = "text"
    env.out.print(Match.any_val((text, 2)))
    let other: AnyBoxOrS = NoSup("o")
    env.out.print(Match.any_box((other, 2)))

    let in_place: (U16, Byte) = (7, U8(1))
    env.out.print(Match.in_place(in_place))
    let tuple_in_place: ((U32, U32), Byte) = ((8, 9), U8(1))
    env.out.print(Match.in_place(tuple_in_place))
    let as_object: (FirstElement, Byte) = (U16(7), U8(1))
    env.out.print(Match.in_place(as_object))
    let nosup_tuple: ((Byte, U8), Byte) = ((U8(5), 6), U8(1))
    env.out.print(Match.in_place(nosup_tuple))
