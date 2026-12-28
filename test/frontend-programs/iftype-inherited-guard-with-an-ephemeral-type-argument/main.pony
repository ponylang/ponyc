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

  fun print[A: C #any*](env: Env, name: String) =>
    env.out.print(name + ": " + Plain[A].s() + " | " + Aliased[A].s() + " | " +
      Ephemeral[A].s())
