// Except in the last two matches of P, only a ^ in a type argument keeps the
// operand from providing the pattern. The compiler doesn't tell a T[C iso] from
// a T[C iso^] in a match, so it could take an object as a type that it doesn't
// have.
class C

class G[X: #any*]
  new create() => None

trait T[X: #any*]

interface I[X]
  fun i(x: G[X])

type Iso is C iso^
type Aliased[X: #any*] is X!

class Eph is T[C iso^]
class Plain is T[C iso]
class Trn is T[C trn^]
class InAlias is T[Iso]
class InUnion is T[(C iso^ | U8)]
class InTuple is T[(C iso^, U8)]
class Nested is T[G[C iso^]]
class Bang[X: #any*] is T[X!]
class Same[X] is T[X]

trait Sub is T[C iso^]
class Deep is Sub

class Fits
  fun i(x: G[C iso^]) => None

trait WithConstraint[X: #any*]
  fun m[Y: G[X]]()

class Constrained is WithConstraint[C iso^]
  fun m[Y: G[C iso^]]() => None

interface Two[X, Y: #any*]
  fun two(): (G[X] | G[Y])

primitive P
  fun in_trait(x: Eph) =>
    match x | let y: T[C iso] => None end

  fun without_ephemeral(x: Plain) =>
    match x | let y: T[C iso^] => None end

  fun beside_the_trait(x: (T[C iso] | Eph)) =>
    match x | let y: T[C iso] => None end

  fun trn_arg(x: (Trn | None)) =>
    match x | let y: T[C trn] => None end

  fun alias_arg(x: (InAlias | None)) =>
    match x | let y: T[C iso] => None end

  fun union_arg(x: (InUnion | None)) =>
    match x | let y: T[(C iso | U8)] => None end

  fun tuple_arg(x: (InTuple | None)) =>
    match x | let y: T[(C iso, U8)] => None end

  fun nested_arg(x: (Nested | None)) =>
    match x | let y: T[G[C iso]] => None end

  // Bang[C iso^] provides T[C iso].
  fun aliased_arg(x: (Bang[C iso^] | None)) =>
    match x | let y: T[C iso^] => None end

  // The compiler doesn't tell Bang[C iso] from Bang[C iso^] in a match, and
  // Bang[C iso^] provides T[C iso].
  fun aliased_plain_arg(x: (Bang[C iso] | None)) =>
    match x | let y: T[C iso] => None end

  // Aliased[C iso^] is C iso.
  fun aliased_by_alias(x: (Same[Aliased[C iso^]] | None)) =>
    match x | let y: T[C iso^] => None end

  fun through_a_trait(x: (Deep | None)) =>
    match x | let y: T[C iso] => None end

  fun trait_operand(x: (Sub | None)) =>
    match x | let y: T[C iso] => None end

  fun interface_pattern(x: (Fits | None)) =>
    match x | let y: I[C iso] => None end

  fun intersection_operand(x: ((Sub & I[U8]) | None)) =>
    match x | let y: T[C iso] => None end

  fun method_constraint(x: (Constrained | None)) =>
    match x | let y: WithConstraint[C iso] => None end

  fun tuple_element(x: (Eph, U8)) =>
    match x | (let y: T[C iso], let n: U8) => None end

  // The two type arguments relate only when both change.
  fun two_type_args(x: (Two[C iso, U8] | None)) =>
    match x | let y: Two[U8, C iso^] => None end

  // An alias gives the same result as the type that it stands for.
  fun apart_in_alias(x: (G[Iso] | None)) =>
    match x | let y: G[C iso!] => None end

  fun apart_as_written(x: (G[C iso^] | None)) =>
    match x | let y: G[C iso!] => None end

primitive As
  fun apply(x: (Eph | None)) ? =>
    x as T[C iso]

actor Main
  new create(env: Env) => None
