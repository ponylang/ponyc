// An intersection matches when one member provides the other type. A type
// argument with a ^ in another part of the program doesn't change that.
class C

trait T[X: #any*]

trait HasOther
  fun other(): None

interface Named
  fun name(): String

trait Eph is T[C iso^]

class IsEph is (Eph & HasOther)
  fun other(): None => None
  fun name(): String => "IsEph"

class IsPlain is (T[C iso] & HasOther)
  fun other(): None => None

primitive Match
  fun pattern(x: (T[C iso] ref | Eph ref | None)): String =>
    match x
    | let y: (Eph ref & Named ref) => y.name()
    else
      "none"
    end

  fun operand(x: ((Eph ref & HasOther ref) | None)): String =>
    match x
    | let y: IsEph ref => "IsEph"
    else
      "none"
    end

  fun both(x: ((T[C iso] ref & HasOther ref) | None)): String =>
    match x
    | let y: (T[C iso] ref & HasOther ref) => "both"
    else
      "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Match.pattern(IsEph))
    env.out.print(Match.pattern(IsPlain))
    env.out.print(Match.operand(IsEph))
    env.out.print(Match.both(IsPlain))
    env.out.print(Match.both(None))
