"""
A capability on a type alias replaces the capability of the type argument and
its `^` or `!`. So for each type argument, `Id[X] iso` is an `iso`, and it fits
a type parameter with the constraint `C iso`.
"""
class C

type Id[X: #any*] is X
type Aliased[X: #any*] is X!

primitive Cap
  fun apply[A: #any*](): String =>
    iftype A <: C iso then
      "iso"
    elseif A <: C iso^ then
      "iso^"
    elseif A <: C tag then
      "tag"
    else
      "other"
    end

  fun of_iso[A: C iso](): String => Cap[A]()

primitive Generic
  fun apply[X: C #any*](): String =>
    ", ".join([
      Cap[X]()
      Cap.of_iso[Id[X] iso]()
      Cap.of_iso[Aliased[X] iso]()
      Cap[Id[X] iso^]()
      Cap[Id[X^] tag]()
    ].values())

actor Main
  new create(env: Env) =>
    env.out.print(Generic[C iso^]())
    env.out.print(Generic[C iso]())
    env.out.print(Generic[C tag]())
    // The same for an alias with a concrete type argument.
    env.out.print(Cap.of_iso[Id[C iso^] iso]())
    env.out.print(Cap.of_iso[Aliased[C iso] iso]())
