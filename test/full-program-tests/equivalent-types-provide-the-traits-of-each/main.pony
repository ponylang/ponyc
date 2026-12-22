// Two and Three expand to the same type. The type checker can't compare them,
// because it stops after a number of nested levels. A value still has to match
// Tr[Two] when it's made as a C[Two], and Tr[Three] when it's made as a
// C[Three], whichever of the two reach finds first. D is C with the types the
// other way around.

class val A
class val Box[T]
  new val create() => None

type Two is (A | Box[(A | Box[Two])])
type Three is (A | Box[(A | Box[(A | Box[Three])])])

trait val Tr[T]
  fun g(): U32

class val C[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 7

class val D[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 8

primitive M
  fun three(x: Any val): String =>
    match x
    | let t: Tr[Three] => "matched " + t.g().string()
    else
      "no match"
    end

  fun two(x: Any val): String =>
    match x
    | let t: Tr[Two] => "matched " + t.g().string()
    else
      "no match"
    end

  fun call_three(t: Tr[Three]): String => t.g().string()
  fun call_two(t: Tr[Two]): String => t.g().string()

actor Main
  new create(env: Env) =>
    env.out.print(M.three(C[Three]))
    env.out.print(M.call_three(C[Three]))
    let other_c: Any val = C[Two]
    env.out.print(M.two(D[Two]))
    env.out.print(M.call_two(D[Two]))
    let other_d: Any val = D[Three]
    if (other_c is None) or (other_d is None) then env.out.print("None") end
