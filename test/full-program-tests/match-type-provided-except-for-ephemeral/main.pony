// Each pattern provides the operand except for a ^ in a type argument. The
// objects get there through a match on Any, which can't tell a T[X iso] from a
// T[X iso^]. A pattern takes only the objects of its own type.
class X

trait T[A]
  fun name(): String

trait Q
  fun qname(): String => " and Q"

class ClassEph is T[X iso^]
  fun name(): String => "ClassEph"

class ClassPlain is T[X iso]
  fun name(): String => "ClassPlain"

trait TraitEph is T[X iso^]
class HasTraitEph is TraitEph
  fun name(): String => "HasTraitEph"

trait TraitPlain is (T[X iso] & Q)
class HasTraitPlain is TraitPlain
  fun name(): String => "HasTraitPlain"

primitive Hold
  fun plain(x: Any ref): (T[X iso] ref | None) =>
    match x | let t: T[X iso] ref => t end

  fun eph(x: Any ref): (T[X iso^] ref | None) =>
    match x | let t: T[X iso^] ref => t end

primitive Match
  fun plain(x: T[X iso] ref): String =>
    match x
    | let k: ClassEph ref => "class " + k.name()
    | let k: TraitEph ref => "trait " + k.name()
    else
      "else " + x.name()
    end

  fun eph(x: T[X iso^] ref): String =>
    match x
    | let k: ClassPlain ref => "class " + k.name()
    | let k: TraitPlain ref => "trait " + k.name() + k.qname()
    else
      "else " + x.name()
    end

actor Main
  new create(env: Env) =>
    let all: Array[Any ref] =
      [ClassEph; ClassPlain; HasTraitEph; HasTraitPlain]

    for a in all.values() do
      match Hold.plain(a)
      | let t: T[X iso] ref => env.out.print("plain: " + Match.plain(t))
      end

      match Hold.eph(a)
      | let t: T[X iso^] ref => env.out.print("eph: " + Match.eph(t))
      end
    end
