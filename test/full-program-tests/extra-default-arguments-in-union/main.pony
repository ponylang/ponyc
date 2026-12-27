// A call on a union runs each member's own method. The ones with more
// parameters evaluate their default arguments, in any order of the members.
class A
  new create() => None
  fun string(): String => "A"

class B
  new create() => None
  fun string(excited: Bool = false): String =>
    "B" + (if excited then "!" else "" end)

class C2
  new create() => None
  fun string(n: U8 = 3, s: String = "c"): String => s + n.string()

primitive P
  fun ab(x: (A | B)): String => x.string()
  fun ba(x: (B | A)): String => x.string()
  fun abc(x: (B | C2 | A)): String => x.string()

actor Main
  new create(env: Env) =>
    env.out.print(P.ab(A) + P.ab(B) + P.ba(A) + P.ba(B))
    env.out.print(P.abc(A) + P.abc(B) + P.abc(C2))
