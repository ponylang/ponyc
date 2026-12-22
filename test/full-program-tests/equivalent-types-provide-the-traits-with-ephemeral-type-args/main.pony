// The type checker treats C[Give[X iso]] and C[Hold[X iso]] as two types,
// because only Give has a ^ in it. So each provides the trait with its own type
// argument and not the other. A value has to match the trait that its type
// provides, and calls through a trait or a union have to find the method. The
// same goes for an object that a generic class makes. The program uses the two
// versions of D and F in the opposite order from those of C and E.

class X
class I[A]

type Give[A] is (I[A^] | None)
type Hold[A] is (None | I[A])

trait Tr[A]
  fun name(): String

class C[A] is Tr[A]
  fun name(): String => "C"

class D[A] is Tr[A]
  fun name(): String => "D"

class E[A]
  fun name(): String => "E"

class F[A]
  fun name(): String => "F"

primitive P
  fun give(a: (Tr[Give[X iso]] | String)): String =>
    match a
    | let t: Tr[Give[X iso]] => "matched " + t.name()
    | let s: String => "String of size " + s.size().string()
    end

  fun hold(a: (Tr[Hold[X iso]] | String)): String =>
    match a
    | let t: Tr[Hold[X iso]] => "matched " + t.name()
    | let s: String => "String of size " + s.size().string()
    end

  fun union_give(a: (E[Give[X iso]] | F[Give[X iso]])): String => a.name()
  fun union_hold(a: (E[Hold[X iso]] | F[Hold[X iso]])): String => a.name()

class Make[A]
  fun c(): (Tr[A] | String) => C[A]
  fun kind(): String =>
    iftype A <: Give[X iso] then "give" else "hold" end

actor Main
  new create(env: Env) =>
    env.out.print(P.give(C[Give[X iso]]))
    env.out.print(P.hold(C[Hold[X iso]]))
    env.out.print(P.hold(D[Hold[X iso]]))
    env.out.print(P.give(D[Give[X iso]]))
    match Make[Give[X iso]].c()
    | let t: Tr[Give[X iso]] => env.out.print("made " + t.name())
    | let s: String => env.out.print("String of size " + s.size().string())
    end
    match Make[Hold[X iso]].c()
    | let t: Tr[Hold[X iso]] => env.out.print("made " + t.name())
    | let s: String => env.out.print("String of size " + s.size().string())
    end
    env.out.print(Make[Give[X iso]].kind())
    env.out.print(Make[Hold[X iso]].kind())
    env.out.print(P.union_give(E[Give[X iso]]))
    env.out.print(P.union_hold(E[Hold[X iso]]))
    env.out.print(P.union_hold(F[Hold[X iso]]))
    env.out.print(P.union_give(F[Give[X iso]]))
