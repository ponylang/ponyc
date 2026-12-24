// With A as Stringable, the first case of show takes a String and a None, and
// only a Failure reaches the second case. That case can't match a Failure, so
// it is left out, although the pattern isn't safe for every type of the match.
// With A as C box, the first case of box_first takes every C, and only a None
// reaches the second case. In any_first, a D reaches the second case through
// either member of the match type, but no C does. In left_denied and left_none,
// the first case doesn't take every value of the second case's type: a D could
// reach that case. With A as D box, it can't safely take any D, and with A as C
// box, only a None is left. left_in_aliases is left_none with the C and the
// None in aliases.
class C
class D
class val Failure

type Rest is (Inner | None)
type Inner is (C ref | U8)

primitive P
  fun show[A](x: (A | None | Failure)): String =>
    match \exhaustive\ x
    | let a: A! => "value"
    | None => "none"
    | let f: Failure => "failure"
    end

  fun show_else[A](x: (A | None | Failure)): String =>
    match x
    | let a: A! => "value"
    | None => "none"
    else
      "failure"
    end

  fun box_first[A](x: (A | C ref | None)): String =>
    match x
    | let b: C box => "box"
    | let r: C ref => "ref"
    else
      "else"
    end

  fun any_first[A](x: (A | Any ref)): String =>
    match x
    | let b: C box => "box"
    | let r: C ref => "ref"
    else
      "else"
    end

  fun left_denied[A](x: (A | C ref)): String =>
    match x
    | let b: C box => "box"
    | let r: (C ref | D ref) => "ref"
    else
      "else"
    end

  fun left_none[A](x: (A | C ref | None)): String =>
    match x
    | let b: C box => "box"
    | let r: (C ref | D ref) => "ref"
    else
      "else"
    end

  fun left_in_aliases[A](x: (A | Rest)): String =>
    match x
    | let b: C box => "box"
    | let r: (C ref | D ref) => "ref"
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.show[String]("s"))
    env.out.print(P.show[String](None))
    env.out.print(P.show[String](Failure))
    env.out.print(P.show[Stringable]("s"))
    env.out.print(P.show[Stringable](None))
    env.out.print(P.show[Stringable](Failure))
    env.out.print(P.show_else[Stringable](None))
    env.out.print(P.show_else[Stringable](Failure))
    env.out.print(P.box_first[C box](C))
    env.out.print(P.box_first[C box](None))
    env.out.print(P.any_first[Any box](C))
    env.out.print(P.any_first[Any box](D))
    env.out.print(P.left_denied[D box](C))
    env.out.print(P.left_denied[D box](D))
    env.out.print(P.left_none[C box](C))
    env.out.print(P.left_none[C box](None))
    env.out.print(P.left_in_aliases[C box](C))
    env.out.print(P.left_in_aliases[C box](None))
