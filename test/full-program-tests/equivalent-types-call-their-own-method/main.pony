// E[Three] can become an E[Four] through an E[One], because the type checker
// can compare One with Three and with Four. E[Three] doesn't provide Tr[Four]
// itself, so a call through Tr[Four] has to find E's method from what E[Four]
// provides. Other also provides Tr[Four], and its method returns 1.
//
// The program uses E[Three] before E[Four] and Tr[Four]. It uses Late[Four]
// and Tl[Four] before Late[Three].

class val A
class val Box[T]
  new val create() => None

type One is (A | Box[One])
type Three is (A | Box[(A | Box[(A | Box[Three])])])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])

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
  fun e_as_four(x: Any val): String =>
    match x
    | let e: E[Four] => call(e)
    else
      "no match"
    end

  fun other(): String => call(Other[Four])
  fun call(t: Tr[Four]): String => t.g().string()

primitive Second
  fun late_as_four(x: Any val): String =>
    match x
    | let l: Late[Four] => call(l)
    else
      "no match"
    end

  fun call(t: Tl[Four]): String => t.g().string()

primitive MakeLate
  fun apply(): Any val => Late[Three]

primitive Connect
  fun apply(): (Any val, Any val) => (E[One], Late[One])

actor Main
  new create(env: Env) =>
    env.out.print(First.e_as_four(E[Three]))
    env.out.print(First.other())
    env.out.print(Second.call(OtherLate[Four]))
    env.out.print(Second.call(Late[Four]))
    env.out.print(Second.late_as_four(MakeLate()))
    let ones = Connect()
    if (ones._1 is None) or (ones._2 is None) then env.out.print("None") end
