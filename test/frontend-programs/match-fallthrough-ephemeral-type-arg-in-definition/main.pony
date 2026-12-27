// The first case of each match can take the object, and its guard can keep a
// reference to it. When the guard is false, the second case would get an iso
// that isn't unique. The ^ that decides whether the two types match comes from
// a definition.
class C
class G[X: #any*]

trait T[X: #any*]
  fun ref me(): Any ref

type Iso is C iso^

trait T2[X: #any*] is T[X]

class Eph is T[C iso^]
  fun ref me(): Any ref => this

class Plain is T[C iso]
  fun ref me(): Any ref => this

class Deep is T2[Iso]
  fun ref me(): Any ref => this

class Generic[X] is T2[(Iso | X)]
  fun ref me(): Any ref => this

class Bang[X: #any*] is T[X!]
  fun ref me(): Any ref => this

class NestedBang[X: #any*, Y] is T[(G[X!], Y)]
  fun ref me(): Any ref => this

interface WithEph
  fun g(): G[C iso^]

interface WithArg[X: #any*]
  fun g(): G[X]

class InInterface is T[WithEph]
  fun ref me(): Any ref => this

class Keep
  var kept: (Any ref | None) = None
  fun ref keep(a: Any ref): Bool => kept = a; false

  fun ref in_trait(x: Eph iso) =>
    match consume x
    | let t: T[C iso^] ref if keep(t.me()) => None
    | let k: Eph iso => None
    end

  fun ref without_ephemeral(x: Plain iso) =>
    match consume x
    | let t: T[C iso] ref if keep(t.me()) => None
    | let k: Plain iso => None
    end

  fun ref through_a_trait(x: Deep iso) =>
    match consume x
    | let t: T[C iso^] ref if keep(t.me()) => None
    | let k: Deep iso => None
    end

  fun ref generic_class(x: Generic[U8] iso) =>
    match consume x
    | let t: T[(C iso^ | U8)] ref if keep(t.me()) => None
    | let k: Generic[U8] iso => None
    end

  fun ref aliased(x: Bang[C iso^] iso) =>
    match consume x
    | let t: T[C iso] ref if keep(t.me()) => None
    | let k: Bang[C iso^] iso => None
    end

  fun ref nested_aliased(x: NestedBang[C iso^, U8] iso) =>
    match consume x
    | let t: T[(G[C iso], U8)] ref if keep(t.me()) => None
    | let k: NestedBang[C iso^, U8] iso => None
    end

  fun ref interface_arg(x: InInterface iso) =>
    match consume x
    | let t: T[WithArg[C iso^]] ref if keep(t.me()) => None
    | let k: InInterface iso => None
    end

  fun ref class_first(x: T[C iso^] iso) =>
    match consume x
    | let k: Eph ref if keep(k.me()) => None
    | let t: T[C iso^] iso => None
    end

actor Main
  new create(env: Env) => None
