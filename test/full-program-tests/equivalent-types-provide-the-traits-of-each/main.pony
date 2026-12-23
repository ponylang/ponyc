// Three and Four expand to the same type. The compiler can't compare them,
// because it stops after a number of nested levels. A value still has to match
// Tr[Three] when it's made as a C[Three], and Tr[Four] when it's made as a
// C[Four], whichever of the two reach finds first. D is C with the types the
// other way around.

class val A
class val Box[T]
  new val create() => None

type Three is (A | Box[(A | Box[(A | Box[Three])])])
type Four is (A | Box[(A | Box[(A | Box[(A | Box[Four])])])])

trait val Tr[T]
  fun g(): U32

class val C[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 7

class val D[T] is Tr[T]
  new val create() => None
  fun g(): U32 => 8

primitive M
  fun four(x: Any val): String =>
    match x
    | let t: Tr[Four] => "matched " + t.g().string()
    else
      "no match"
    end

  fun three(x: Any val): String =>
    match x
    | let t: Tr[Three] => "matched " + t.g().string()
    else
      "no match"
    end

  fun call_four(t: Tr[Four]): String => t.g().string()
  fun call_three(t: Tr[Three]): String => t.g().string()

actor Main
  new create(env: Env) =>
    env.out.print(M.four(C[Four]))
    env.out.print(M.call_four(C[Four]))
    let other_c: Any val = C[Three]
    env.out.print(M.three(D[Three]))
    env.out.print(M.call_three(D[Three]))
    let other_d: Any val = D[Four]
    if (other_c is None) or (other_d is None) then env.out.print("None") end
