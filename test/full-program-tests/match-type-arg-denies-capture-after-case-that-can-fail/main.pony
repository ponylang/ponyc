// A case covers the values of its type only when it takes them all. A guard or
// a value pattern can be false, so a value can reach the case after it, which
// isn't safe for these type arguments.
class C
  let n: U8
  new create(n': U8) => n = n'
  fun eq(that: C box): Bool => n == that.n

primitive P
  fun guarded[A](x: (A | C ref), b: Bool): String =>
    match x
    | let t: Any tag if b => "guarded"
    | let r: C ref => "ref"
    else
      "else"
    end

  fun value[A](x: (A | C ref), c: C): String =>
    match x
    | c => "equal"
    | let r: C ref => "ref"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.guarded[C box](C(1), false))
    env.out.print(P.value[C box](C(1), C(2)))
