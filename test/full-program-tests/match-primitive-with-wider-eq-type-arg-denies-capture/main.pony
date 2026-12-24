// K and L get an eq that takes any value, but the pattern K matches only a K.
// No value reaches the second case that it could take: a C with an L isn't one.
class C
class D
trait val Same
  fun eq(that: Any box): Bool => this is that
  fun ne(that: Any box): Bool => not eq(that)
primitive K is Same
primitive L is Same

// The type of eq's parameter is an intersection, which takes an E too.
trait Tv
trait Tw
primitive M is (Tv & Tw)
  fun eq(that: (Tv box & Tw box)): Bool => this is that
  fun ne(that: (Tv box & Tw box)): Bool => not eq(that)
class E is (Tv & Tw)

// Only one member of the type of eq's parameter takes an N.
primitive N is Tv
  fun eq(that: (N val | D tag)): Bool => this is that
  fun ne(that: (N val | D tag)): Bool => not eq(that)

primitive P
  fun f[A](x: ((A | C ref), (K | L))): String =>
    match x
    | (let b: C box, K) => "box K"
    | (let r: (C ref | D ref), K) => "ref K"
    else
      "else"
    end

  // The same, in a tuple with a pattern that calls eq.
  fun beside_value[A](x: ((A | C ref), (K | L), U8)): String =>
    match x
    | (let b: C box, K, _) => "box K"
    | (let r: (C ref | D ref), K, 1) => "ref K"
    else
      "else"
    end

  fun nested[A](x: (((A | C ref), (K | L), U8), U8)): String =>
    match x
    | ((let b: C box, K, _), _) => "box K"
    | ((let r: (C ref | D ref), K, 1), _) => "ref K"
    else
      "else"
    end

  fun intersection[A](x: ((A | C ref), (M | E ref))): String =>
    match x
    | (let b: C box, M) => "box M"
    | (let r: (C ref | D ref), M) => "ref M"
    else
      "else"
    end

  // An N behind a Tv box can't be taken as an N val.
  fun one_member[A](x: (A | None)): String =>
    match x
    | N => "N"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[D box]((C, K)))
    env.out.print(P.f[D box]((D, K)))
    env.out.print(P.f[D box]((C, L)))
    env.out.print(P.beside_value[D box]((C, K, 1)))
    env.out.print(P.beside_value[D box]((D, K, 1)))
    env.out.print(P.beside_value[D box]((C, L, 1)))
    env.out.print(P.nested[D box](((C, K, 1), 1)))
    env.out.print(P.nested[D box](((D, K, 1), 1)))
    env.out.print(P.nested[D box](((C, L, 1), 1)))
    env.out.print(P.intersection[D box]((C, M)))
    env.out.print(P.intersection[D box]((D, M)))
    env.out.print(P.intersection[D box]((C, E)))
    env.out.print(P.one_member[N](N))
    env.out.print(P.one_member[Tv box](N))
