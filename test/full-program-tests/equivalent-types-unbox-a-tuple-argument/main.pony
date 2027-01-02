// A match can take a tuple with a C[Two] in it as a tuple with a C[Three],
// because they're one type. K.f gets that tuple boxed through Tr and unboxes
// it, so the unboxing has to accept both ways of writing the tuple's type.

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

// ponyc can't compare Two and Three, because it takes too many steps. But
// Two is the same type as One, and so is Three.
interface val Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface val R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]
  fun guard(): TwoGuard

interface val R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]
  fun guard(): TwoGuard

type One is Mid
type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]

class val C[A]
  let n: U32 = 42

type Pairs is ((U64, C[Three]) | (String, C[Three]))

trait Tr
  fun f(x: Pairs): String

class K is Tr
  fun f(x: ((U64 | String), C[Three])): String =>
    match x._1
    | let a: U64 => "U64 " + a.string() + " " + x._2.n.string()
    | let b: String => "String " + b + " " + x._2.n.string()
    end

actor Main
  new create(env: Env) =>
    let k: Tr = K
    let pairs = [as Any val:
      (U64(7), C[Two])
      ("seven", C[Two])
      (U64(1), C[Three])
      ("one", C[Three])
      (U64(2), C[One])
      ("two", C[One])
    ]
    for pair in pairs.values() do
      match pair
      | let p: Pairs => env.out.print(k.f(p))
      else
        env.out.print("no match")
      end
    end
