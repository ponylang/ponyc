// Types can be equivalent and differ in where a ^ is written: in a type
// argument or in the signature of a method. A union of tuples with one of them
// has to be stored like a union with the other.

class C

class G[A: #any*]

interface val Give[A: #any*]
  fun give(): A
  fun extra(): U8

interface val GivePlain
  fun give(): String iso
  fun extra(): U8

interface val GiveEphemeral
  fun give(): String iso^

interface val Take[A]
  fun take(a: A): U8
  fun extra(): U8

interface val TakeIso
  fun take(a: String iso): U8

class val Both
  fun extra(): U8 => 1
  fun take(a: String iso): U8 => a.size().u8()
  fun give(): String iso^ => recover String.>append("abc") end

interface val Boxes[A, B: #any*]
  fun first(): G[A] box
  fun second(): G[B] box
  fun number(): U8

class val TwoBoxes
  let a: G[C iso] = G[C iso]
  let b: G[C iso^] = G[C iso^]
  new val create() => None
  fun first(): G[C iso] box => a
  fun second(): G[C iso^] box => b
  fun number(): U8 => 5

interface val HasNumber
  fun number(): U8

// The guard of the first method holds for C iso^ and not for C iso.
class val Guarded[A: C #send*]
  new val create() => None
  fun number(): String iftype A <: C iso^ => "a"
  fun number(): U8 iftype A <: C iso => 6
  fun number(): (U8 | String) => 7

type Narrow is (Take[String iso], Give[String iso^], U32)
type Wide is (TakeIso, GiveEphemeral, U32)
type Mixed is (Boxes[C iso, C iso^], U32)

primitive Push[Wider: Any val]
  fun apply[X: Any val](a: Array[(X | Wider)], x: X) => a.push(x)

actor Main
  new create(env: Env) =>
    let both: Both val = Both

    // Give[String iso] and GivePlain are equivalent.
    let a = Array[((Give[String iso], U32) | (GiveEphemeral, U32))]
    let b: Array[((GivePlain, U32) | (GiveEphemeral, U32))] = a
    let x: (GivePlain, U32) = (both, 77)
    b.push(x)
    try
      match a(0)?
      | (_, let n: U32) => env.out.print(n.string())
      end
    end

    let f = @{(x: ((Give[String iso], U32) | (GiveEphemeral, U32))): U32 =>
      match x | (_, let n: U32) => n end}
    let g: @{(((GivePlain, U32) | (GiveEphemeral, U32))): U32} = f
    env.out.print(g(x).string())

    // One element of Narrow only fits Wide with the ^, and one only without.
    let wide = Array[Wide]
    Push[Wide][Narrow](wide, (both, both, 78))
    try env.out.print(wide(0)?._3.string()) end
    try env.out.print(wide(0)?._2.give().size().string()) end

    // The ^ is in the signatures of TwoBoxes.
    let mixed = Array[Mixed]
    Push[Mixed][(TwoBoxes, U32)](mixed, (TwoBoxes, 79))
    try env.out.print(mixed(0)?._2.string()) end
    try env.out.print(mixed(0)?._1.number().string()) end

    let numbers = Array[(HasNumber, U32)]
    Push[(HasNumber, U32)][(Guarded[C iso], U32)](numbers, (Guarded[C iso], 80))
    try env.out.print(numbers(0)?._2.string()) end
    try env.out.print(numbers(0)?._1.number().string()) end
