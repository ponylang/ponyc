// Each match has two structs that differ only in a type argument, one of them
// with a ^, which the type descriptors leave out. The structs are different
// types without the ^ too, so each value must reach its own case.
class C
class X
class Y
class Z

struct S[A]
  var x: U64 = 7

type SXY is S[(Y iso^ | X iso^)]
type SXYZ is S[(X iso | Y iso | Z iso)]
type SU8 is S[((X iso | Y iso), U8)]
type SU16 is S[((Y iso | X iso), U16)]

primitive P
  fun capability(x: ((S[C ref] ref, U8) | (S[C iso^] ref, U8))): String =>
    match x
    | (let s: S[C iso^] ref, let n: U8) => "iso"
    | (let s: S[C ref] ref, let n: U8) => "ref"
    end

  fun members(x: ((SXY ref, U8) | (SXYZ ref, U8))): String =>
    match x
    | (let s: SXYZ ref, let n: U8) => "xyz"
    | (let s: SXY ref, let n: U8) => "xy"
    end

  fun tuple_arg(x: ((SU8 ref, U8) | (SU16 ref, U8))): String =>
    match x
    | (let s: SU8 ref, let n: U8) => "u8"
    | (let s: SU16 ref, let n: U8) => "u16"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.capability((S[C ref], 1)))
    env.out.print(P.capability((S[C iso^], 1)))
    env.out.print(P.members((S[(X iso | Y iso | Z iso)], 1)))
    env.out.print(P.members((S[(Y iso^ | X iso^)], 1)))
    env.out.print(P.tuple_arg((S[((X iso | Y iso), U8)], 1)))
    env.out.print(P.tuple_arg((S[((Y iso | X iso), U8)], 1)))
    env.out.print(P.tuple_arg((S[((Y iso | X iso), U16)], 1)))
    env.out.print(Array[S[((Y iso^ | X iso^), U8)]].size().string())
