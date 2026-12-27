// An X iso! is an X tag, and an X trn! is an X box, also inside another type
// argument. So each pair of types below is one type, and each match takes the
// object.
class X

class G[A]

interface MakesAlias
  fun f(): X iso!

interface MakesTag
  fun f(): X tag

type OrNone[A] is (A | None)
type RecAlias is (X iso! | None | G[RecAlias])
type RecTag is (X tag | None | G[RecTag])

primitive Matches
  fun tuple(a: Any ref): String =>
    match a | let _: G[(X tag, U8)] => "ok" else "bad" end

  fun union(a: Any ref): String =>
    match a | let _: G[(X tag | None)] => "ok" else "bad" end

  fun one(a: Any ref): String =>
    match a | let _: G[X tag] => "ok" else "bad" end

  fun structural(a: Any ref): String =>
    match a | let _: G[MakesTag] => "ok" else "bad" end

  fun recursive(a: Any ref): String =>
    match a | let _: G[RecTag] => "ok" else "bad" end

  fun lambda(a: Any ref): String =>
    match a | let _: G[{(X tag): X tag} val] => "ok" else "bad" end

  fun intersection(a: Any ref): String =>
    match a
    | let _: G[(MakesTag box & Stringable box)] => "ok"
    else
      "bad"
    end

  fun nested(a: Any ref): String =>
    match a | let _: G[G[G[X box]] val] => "ok" else "bad" end

primitive Make[A]
  fun tuple(): Any ref => G[(A!, U8)]
  fun union(): Any ref => G[(A! | None)]
  fun alias_of_union(): Any ref => G[OrNone[A]!]
  fun union_of_same(): Any ref => G[(A! | X tag)]
  fun lambda(): Any ref => G[{(A!): A!} val]
  fun nested(): Any ref => G[G[G[A!]] val]

actor Main
  new create(env: Env) =>
    env.out.print("tuple " + Matches.tuple(Make[X iso].tuple()))
    env.out.print("union " + Matches.union(Make[X iso].union()))
    env.out.print("alias of a union " +
      Matches.union(Make[X iso].alias_of_union()))
    env.out.print("union of the same type " +
      Matches.one(Make[X iso].union_of_same()))
    env.out.print("structural " + Matches.structural(G[MakesAlias]))
    env.out.print("recursive " + Matches.recursive(G[RecAlias]))
    env.out.print("lambda " + Matches.lambda(Make[X iso].lambda()))
    env.out.print("intersection " +
      Matches.intersection(G[(MakesAlias trn! & Stringable trn!)]))
    env.out.print("nested " + Matches.nested(Make[X trn].nested()))
