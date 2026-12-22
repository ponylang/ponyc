// E[Two] can become an E[Three] through an E[One], because the type checker can
// compare One with Two and with Three. E[Two] doesn't provide Tr[Three] itself,
// so a call through Tr[Three] has to find E's method from what E[Three]
// provides. Other also provides Tr[Three], and its method returns 1.
//
// The program uses E[Two] before E[Three] and Tr[Three]. It uses Late[Three]
// and Tl[Three] before Late[Two].

class val A
class val Box[T]
  new val create() => None

type One is (A | Box[One])
type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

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
