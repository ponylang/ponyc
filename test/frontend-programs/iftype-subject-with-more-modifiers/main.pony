"""
The subject of an iftype can have more than one `!` or `^` after expanding its
type aliases. Each of them applies to the type argument, in order. This prints
the capability that each subject gets for each type argument, or `same` if no
condition holds, as for a `ref` and a `val`. The last word on these lines is
`none`, for conditions that no type argument meets. Then it prints which guard
each type argument selects, and which elements of a tuple a condition matches.
After that, it prints which method two type arguments select: first if a class
or a primitive has a different guard from its trait, and then if two guards are
in the same type. Last, it prints which condition, guard and method a generic
class selects. The `!` and `^` don't change the type argument of the class.
"""
class C
class G[X: Any #any*]

type Id[X: Any #any*] is X
type AliasThenConsume[X: Any #any*] is Id[X!]^
type ConsumeThenAlias[X: Any #any*] is Id[X^]!
type Pair[X: Any #any*, Y: Any #any*] is (X, Y)

primitive Subjects
  fun alias_consume[A: C #any*](): String =>
    iftype Id[A!]^ <: C iso^ then "iso^"
    elseif Id[A!]^ <: C iso then "iso"
    elseif Id[A!]^ <: C trn^ then "trn^"
    elseif Id[A!]^ <: C trn then "trn"
    elseif Id[A!]^ <: C box then "box"
    elseif Id[A!]^ <: C tag then "tag"
    else "same"
    end

  fun alias_alias[A: C #any*](): String =>
    iftype Id[A!]! <: C iso^ then "iso^"
    elseif Id[A!]! <: C iso then "iso"
    elseif Id[A!]! <: C trn^ then "trn^"
    elseif Id[A!]! <: C trn then "trn"
    elseif Id[A!]! <: C box then "box"
    elseif Id[A!]! <: C tag then "tag"
    else "same"
    end

  fun consume_alias[A: C #any*](): String =>
    iftype Id[A^]! <: C iso^ then "iso^"
    elseif Id[A^]! <: C iso then "iso"
    elseif Id[A^]! <: C trn^ then "trn^"
    elseif Id[A^]! <: C trn then "trn"
    elseif Id[A^]! <: C box then "box"
    elseif Id[A^]! <: C tag then "tag"
    else "same"
    end

  fun body_alias_consume[A: C #any*](): String =>
    iftype AliasThenConsume[A] <: C iso^ then "iso^"
    elseif AliasThenConsume[A] <: C iso then "iso"
    elseif AliasThenConsume[A] <: C trn^ then "trn^"
    elseif AliasThenConsume[A] <: C trn then "trn"
    elseif AliasThenConsume[A] <: C box then "box"
    elseif AliasThenConsume[A] <: C tag then "tag"
    else "same"
    end

  fun body_consume_alias[A: C #any*](): String =>
    iftype ConsumeThenAlias[A] <: C iso^ then "iso^"
    elseif ConsumeThenAlias[A] <: C iso then "iso"
    elseif ConsumeThenAlias[A] <: C trn^ then "trn^"
    elseif ConsumeThenAlias[A] <: C trn then "trn"
    elseif ConsumeThenAlias[A] <: C box then "box"
    elseif ConsumeThenAlias[A] <: C tag then "tag"
    else "same"
    end

  fun body_and_written[A: C #any*](): String =>
    iftype AliasThenConsume[A]! <: C iso^ then "iso^"
    elseif AliasThenConsume[A]! <: C iso then "iso"
    elseif AliasThenConsume[A]! <: C trn^ then "trn^"
    elseif AliasThenConsume[A]! <: C trn then "trn"
    elseif AliasThenConsume[A]! <: C box then "box"
    elseif AliasThenConsume[A]! <: C tag then "tag"
    else "same"
    end

  // No type argument meets any of these. For a C iso^, `(A!)!` is a C tag and
  // `(A!)^` is a C iso^.
  fun unmet[A: C #any*, B: C iso, D: C #any](): String =>
    iftype Id[A!]! <: B then "B"
    elseif Id[A!]! <: D iso then "D iso"
    elseif Id[A!]! <: C trn then "trn"
    elseif Id[A!]^ <: C iso then "^ iso"
    elseif Id[A!]^ <: C trn then "^ trn"
    elseif (Id[A!]!, D) <: (C iso, C val) then "tuple"
    else unmet_guard[A]()
    end

  fun unmet_guard[A: C #any*](): String => "none"
  fun unmet_guard[A: C #any*](): String iftype Id[A!]! <: C iso => "guard"

primitive Guards
  // Each guard matches a capability that the ones before it don't: a tag, then
  // an iso, then an iso^.
  fun f[A: C #any*](): String => "none"
  fun f[A: C #any*](): String iftype Id[A^]! <: C tag => "(A^)! tag"
  fun f[A: C #any*](): String iftype Id[A!]^ <: C tag => "(A!)^ tag"
  fun f[A: C #any*](): String iftype Id[A!]! <: C tag => "(A!)! tag"

trait Inherited[P: C #any*]
  fun f(): String => "none"
  fun f(): String iftype Id[P!]^ <: C iso^ => "(P!)^ iso^"
  fun f(): String iftype Id[P!]! <: C tag => "(P!)! tag"

class Plain[A: C #any*] is Inherited[A]
class Aliased[A: C #any*] is Inherited[A!]

class Overridden[A: C #any*] is Inherited[A]
  fun f(): String iftype AliasThenConsume[A] <: C iso^ => "overridden"

trait TwoParams[P: C #any*, Q: C tag]
  fun f(): String => "none"
  fun f(): String iftype P! <: Q => "inherited"

class AliasedArgument[A: C #any*, B: C tag] is TwoParams[A!, B]
  fun f(): String iftype A <: B => "local"

trait val TwoMethodParams
  fun f[A: C #send*, B: C tag](): String => "none"
  fun f[A: C #send*, B: C tag](): String iftype Id[A!]! <: B => "inherited"

primitive AliasedSubject is TwoMethodParams
  fun f[A: C #send*, B: C tag](): String iftype A <: B => "local"

primitive TwoGuards
  fun f[A: C #any*, B: C box](): String => "none"
  fun f[A: C #any*, B: C box](): String iftype B <: A => "first"
  fun f[A: C #any*, B: C box](): String iftype Id[A!]! <: B => "second"

  fun g[A: C #any*, B: Id[A!]!](): String => "none"
  fun g[A: C #any*, B: Id[A!]!](): String iftype A <: C tag => "first"
  fun g[A: C #any*, B: Id[A!]!](): String iftype B <: C tag => "second"

primitive ConsumeThenAliasOfGeneric
  fun body[A: Any #any](): String =>
    iftype Id[A^]! <: G[C iso] ref then "iso"
    elseif Id[A^]! <: G[C iso^] ref then "iso^"
    elseif Id[A^]! <: G[C trn] ref then "trn"
    elseif Id[A^]! <: G[C trn^] ref then "trn^"
    else "none"
    end

  fun guard[A: Any #any](): String => "none"
  fun guard[A: Any #any](): String iftype Id[A^]! <: G[C iso] ref => "iso"
  fun guard[A: Any #any](): String iftype Id[A^]! <: G[C iso^] ref => "iso^"

trait IsoEphGeneric[A: Any #any]
  fun f(): String => "none"
  fun f(): String iftype Id[A^]! <: G[C iso^] ref => "inherited"

class IsoGeneric[A: Any #any] is IsoEphGeneric[A]
  fun f(): String iftype Id[A^]! <: G[C iso] ref => "local"

primitive Tuples
  fun f[A: C #any*, B: C #any*](): String =>
    {(): String =>
      iftype Pair[A!, B^]! <: (C tag, C iso) then "both"
      else
        iftype Pair[A!, B^]! <: (C tag, C #any*) then "first" else "no" end
      end
    }()

actor Main
  new create(env: Env) =>
    print[C iso^](env, "iso^")
    print[C iso](env, "iso")
    print[C trn^](env, "trn^")
    print[C trn](env, "trn")
    print[C ref](env, "ref")
    print[C val](env, "val")
    print[C box](env, "box")
    print[C tag](env, "tag")
    select[C iso^](env, "iso^")
    select[C iso](env, "iso")
    select[C trn^](env, "trn^")
    select[C trn](env, "trn")
    select[C tag](env, "tag")
    env.out.print("; ".join([
      Tuples.f[C iso, C iso]()
      Tuples.f[C iso, C trn]()
      Tuples.f[C trn, C iso]()
      Tuples.f[C iso^, C iso^]()
    ].values()))
    env.out.print("; ".join([
      AliasedArgument[C iso^, C tag].f()
      AliasedArgument[C iso, C tag].f()
      AliasedArgument[C tag, C tag].f()
      AliasedArgument[C ref, C tag].f()
      AliasedSubject.f[C iso^, C tag]()
      AliasedSubject.f[C iso, C tag]()
      AliasedSubject.f[C tag, C tag]()
      AliasedSubject.f[C val, C tag]()
    ].values()))
    env.out.print("; ".join([
      TwoGuards.f[C trn^, C box]()
      TwoGuards.f[C trn, C box]()
      TwoGuards.f[C box, C box]()
      TwoGuards.f[C iso, C box]()
      TwoGuards.g[C iso, C tag]()
      TwoGuards.g[C tag, C tag]()
      TwoGuards.g[C trn, C box]()
    ].values()))
    env.out.print("; ".join([
      ConsumeThenAliasOfGeneric.body[G[C iso^] ref]()
      ConsumeThenAliasOfGeneric.body[G[C iso] ref]()
      ConsumeThenAliasOfGeneric.body[G[C trn^] ref]()
      ConsumeThenAliasOfGeneric.guard[G[C iso^] ref]()
      ConsumeThenAliasOfGeneric.guard[G[C iso] ref]()
      IsoGeneric[G[C iso^] ref].f()
      IsoGeneric[G[C iso] ref].f()
    ].values()))

  fun print[A: C #any*](env: Env, name: String) =>
    env.out.print(name + ": " + " ".join([
      Subjects.alias_consume[A]()
      Subjects.alias_alias[A]()
      Subjects.consume_alias[A]()
      Subjects.body_alias_consume[A]()
      Subjects.body_consume_alias[A]()
      Subjects.body_and_written[A]()
      Subjects.unmet[A, C iso, C val]()
    ].values()))

  fun select[A: C #any*](env: Env, name: String) =>
    env.out.print(name + ": " + "; ".join([
      Guards.f[A]()
      Plain[A].f()
      Aliased[A].f()
      Overridden[A].f()
    ].values()))
