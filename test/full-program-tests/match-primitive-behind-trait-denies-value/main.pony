// The eq of K takes any box, so a K behind a Tv box can match K. Only the type
// argument makes each case unsafe, and a value that the case could safely take
// reaches it.
trait Tv
trait val Same
  fun eq(that: Any box): Bool => this is that
  fun ne(that: Any box): Bool => not eq(that)
primitive K is (Same & Tv)
class C
class D

// The eq of L takes an L as a Tv box and as a Tw tag.
trait Tw
primitive L is (Tv & Tw)
  fun eq(that: (Tv box | Tw tag)): Bool => this is that
  fun ne(that: (Tv box | Tw tag)): Bool => not eq(that)

// The type of eq's parameter is an intersection.
primitive M is (Tv & Tw)
  fun eq(that: (Tv box & Tw box)): Bool => this is that
  fun ne(that: (Tv box & Tw box)): Bool => not eq(that)

primitive P
  fun alone[A](x: (A | Tv box)): String =>
    match x
    | K => "K"
    else
      "else"
    end

  fun in_tuple[A](x: (Tv box, (A | D val))): String =>
    match x
    | (K, let d: D val) => "K, D val"
    else
      "else"
    end

  fun two_capabilities[A](x: (Tw tag, (A | D val))): String =>
    match x
    | (L, let d: D val) => "L, D val"
    else
      "else"
    end

  fun intersection[A](x: (Tv box, (A | D val))): String =>
    match x
    | (M, let d: D val) => "M, D val"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.alone[None](K))
    env.out.print(P.alone[C tag](K))
    env.out.print(P.in_tuple[None]((K, recover val D end)))
    env.out.print(P.in_tuple[D ref]((K, recover val D end)))
    env.out.print(P.two_capabilities[None]((L, recover val D end)))
    env.out.print(P.two_capabilities[D ref]((L, recover val D end)))
    env.out.print(P.intersection[None]((M, recover val D end)))
    env.out.print(P.intersection[D ref]((M, recover val D end)))
