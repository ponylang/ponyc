"""
A type that inherits a guard runs the method that an iftype with the same
condition selects, also when the type argument for the trait has a `!` or a `^`
of its own. The body uses the type argument with that `!` or `^`.
"""
class C

primitive Name
  fun of[X: C #any*](): String => "other"
  fun of[X: C #any*](): String iftype X <: C tag => "a tag"
  fun of[X: C #any*](): String iftype X <: C iso^ => "an iso^"

trait T[P: C #any*]
  fun a(): String => "-"
  fun a(): String iftype P <: C tag => "tag"
  fun b(): String => "-"
  fun b(): String iftype P! <: C tag => "tag"
  fun c(): String => "-"
  fun c(): String iftype P! <: C iso => "iso"
  fun d(): String => "-"
  fun d(): String iftype P^ <: C iso^ => "iso^"
  fun e(): String => "-"
  fun e(): String iftype P! <: C box or P <: C ref => "or"
  fun f(): String => "-"
  fun f(): String iftype P <: C tag => Name.of[P]()
  fun g(): String => "-"
  fun g(): String iftype P <: C iso^ => Name.of[P]()
  fun s(): String => " ".join([a(); b(); c(); d(); e(); f(); g()].values())

class Plain[A: C #any*] is T[A]
class Aliased[A: C #any*] is T[A!]
class Ephemeral[A: C #any*] is T[A^]
class AliasedAny[A: C #any] is T[A!]
class EphemeralAny[A: C #any] is T[A^]

// Each type parameter has the `!` or the `^` of its own type argument.
trait T2[P: C #any*, Q: C #any*]
  fun a(): String => "-"
  fun a(): String iftype (P!, Q^) <: (C tag, C iso^) => "tuple"
  fun b(): String => "-"
  fun b(): String iftype P! <: C tag and Q! <: C iso => "and"
  fun s(): String => a() + " " + b()

class Two[A: C #any*, B: C #any*] is T2[A!, B^]

// A substituted iso^ or trn^ constraint on a method type parameter stays
// ephemeral in viewpoints, intersections, aliases, and guard checks.
class EphemTarget
class EphemBox[X: Any #any*]
type EphemId[X: Any #any*] is X

trait EphemTrait[B: EphemTarget #any*, A: Any #any*]
  fun bare[N: B](): U8 => 0
  fun bare[N: B](): U8
    iftype B <: EphemTarget iso^ and A <: EphemBox[N->EphemTarget ref] val
  =>
    1

  fun bare_trn[N: B](): U8 => 0
  fun bare_trn[N: B](): U8
    iftype B <: EphemTarget trn^ and A <: EphemBox[N->EphemTarget ref] val
  =>
    1

  fun isect_bb[N: (B & B)](): U8 => 0
  fun isect_bb[N: (B & B)](): U8
    iftype B <: EphemTarget iso^ and A <: EphemBox[N->EphemTarget ref] val
  =>
    1

  fun alias_c[N: EphemId[B]](): U8 => 0
  fun alias_c[N: EphemId[B]](): U8
    iftype B <: EphemTarget iso^ and A <: EphemBox[N->EphemTarget ref] val
  =>
    1

  fun shadow[N: B](): U8 => 0
  fun shadow[N: B](): U8 iftype A <: EphemBox[EphemTarget iso] val => 1
  fun shadow[N: B](): U8 iftype A <: EphemBox[N] val => 2

  fun shadow_trn[N: B](): U8 => 0
  fun shadow_trn[N: B](): U8 iftype A <: EphemBox[EphemTarget trn] val => 1
  fun shadow_trn[N: B](): U8 iftype A <: EphemBox[N] val => 2

class EphemIso[A: Any #any*] is EphemTrait[EphemTarget iso^, A]
class EphemTrn[A: Any #any*] is EphemTrait[EphemTarget trn^, A]

actor Main
  new create(env: Env) =>
    print[C iso](env, "iso")
    print[C iso^](env, "iso^")
    print[C trn](env, "trn")
    print[C trn^](env, "trn^")
    print[C ref](env, "ref")
    print[C val](env, "val")
    print[C box](env, "box")
    print[C tag](env, "tag")

    env.out.print("#any, iso: " + AliasedAny[C iso].s() + " | " +
      EphemeralAny[C iso].s())
    env.out.print("#any, trn: " + AliasedAny[C trn].s() + " | " +
      EphemeralAny[C trn].s())

    env.out.print("iso, iso: " + Two[C iso, C iso].s())
    env.out.print("iso, val: " + Two[C iso, C val].s())
    env.out.print("trn, iso: " + Two[C trn, C iso].s())
    env.out.print("tag, iso^: " + Two[C tag, C iso^].s())

    env.out.print("bare: " +
      EphemIso[EphemBox[EphemTarget iso^] val].bare[EphemTarget iso^]()
        .string() + " " +
      EphemIso[EphemBox[EphemTarget iso] val].bare[EphemTarget iso^]()
        .string())
    env.out.print("bare_trn: " +
      EphemTrn[EphemBox[EphemTarget trn^] val].bare_trn[EphemTarget trn^]()
        .string() + " " +
      EphemTrn[EphemBox[EphemTarget trn] val].bare_trn[EphemTarget trn^]()
        .string())
    env.out.print("isect_bb: " +
      EphemIso[EphemBox[EphemTarget iso^] val].isect_bb[EphemTarget iso^]()
        .string() + " " +
      EphemIso[EphemBox[EphemTarget iso] val].isect_bb[EphemTarget iso^]()
        .string())
    env.out.print("alias_c: " +
      EphemIso[EphemBox[EphemTarget iso^] val].alias_c[EphemTarget iso^]()
        .string() + " " +
      EphemIso[EphemBox[EphemTarget iso] val].alias_c[EphemTarget iso^]()
        .string())
    env.out.print("shadow: " +
      EphemIso[EphemBox[EphemTarget iso] val].shadow[EphemTarget iso^]()
        .string() + " " +
      EphemIso[EphemBox[EphemTarget iso^] val].shadow[EphemTarget iso^]()
        .string() + " " +
      EphemTrn[EphemBox[EphemTarget trn] val].shadow_trn[EphemTarget trn^]()
        .string() + " " +
      EphemTrn[EphemBox[EphemTarget trn^] val].shadow_trn[EphemTarget trn^]()
        .string())

  fun print[A: C #any*](env: Env, name: String) =>
    env.out.print(name + ": " + Plain[A].s() + " | " + Aliased[A].s() + " | " +
      Ephemeral[A].s())
