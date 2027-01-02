// E[Two] can become an E[Three], because One, Two and Three are one type.
// E[Two] doesn't provide Tr[Three] itself, so a call through Tr[Three] has to
// find E's method from what E[Three] provides. Other also provides Tr[Three],
// and its method returns 1.
//
// The program uses E[Two] before E[Three] and Tr[Three]. It uses Late[Three]
// and Tl[Three] before Late[Two].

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

trait val Tr[T]
  fun g(): U32

class val E[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 9

class val Other[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 1

trait val Tl[T]
  fun g(): U32

class val Late[T] is Tl[T]
  new val create() => None
  fun g(): U32 => 8

class val OtherLate[T] is Tl[T]
  new val create() => None
  fun g(): U32 => 1

primitive First
  fun e_as_three(x: Any val): String =>
    match x
    | let e: E[Three] => call(e)
    else
      "no match"
    end

  fun other(): String => call(Other[Three])
  fun call(t: Tr[Three]): String => t.g().string()

primitive Second
  fun late_as_three(x: Any val): String =>
    match x
    | let l: Late[Three] => call(l)
    else
      "no match"
    end

  fun call(t: Tl[Three]): String => t.g().string()

primitive MakeLate
  fun apply(): Any val => Late[Two]

primitive Connect
  fun apply(): (Any val, Any val) => (E[One], Late[One])

actor Main
  new create(env: Env) =>
    env.out.print(First.e_as_three(E[Two]))
    env.out.print(First.other())
    env.out.print(Second.call(OtherLate[Three]))
    env.out.print(Second.call(Late[Three]))
    env.out.print(Second.late_as_three(MakeLate()))
    let ones = Connect()
    if (ones._1 is None) or (ones._2 is None) then env.out.print("None") end
