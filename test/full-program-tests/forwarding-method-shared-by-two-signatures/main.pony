// Q implements B3 and not B2. The call through (B3 & A) has to run Q's `o`,
// whichever `o` ponyc finds first. For ponyc to find the `o` of B2 first, the
// program needs all of `one`, `two`, `g`, the `String iso` in `two` and the
// `String iso^` in `three`. The tuples in B2's union have the shapes that ponyc
// can convert to Q's parameter although they aren't subtypes of it.
class val Wrap[X: #any*]

interface val A
  fun o(x: (U8, U8, U8)): U32

interface val B2
  fun o(x: ((U8, U8, U8) | (U16, U8, U8) | (U8, U8))): U32

interface val B3[X: #any*]
  fun o(x: ((U8, U8, U8) | (U8, U8, U16))): U32
  fun g(): (Wrap[X] | None)

class val Q[X: #any*]
  fun o(x: (U8, U8, (U8 | U16))): U32 =>
    (x._1.u32() * 100) + (x._2.u32() * 10) + match x._3
    | let n: U8 => n.u32()
    | let n: U16 => n.u32()
    end
  fun g(): (Wrap[X] | None) => None

actor Main
  new create(env: Env) =>
    one(None)
    two(None)

    if three() == 123 then
      env.exitcode(1)
    end

  fun one(x: ((B2 & A) | None)) =>
    match x
    | let y: (B2 & A) => y.o((U8(1), U8(2), U8(3)))
    end

  fun two(x: ((B3[String iso] & A) | None)) => None

  fun three(): U32 =>
    let i: (B3[String iso^] & A) = Q[String iso^]
    i.o((U8(1), U8(2), U8(3)))
