// The two members of an intersection provide the other type only together, or
// only a ^ in a type argument keeps them from providing it. An object can have
// both types in each match, so all of these compile.
class C
class G[X: #any*]

trait TA[A: #any*]
  fun ref take(g: G[A] ref): C iso^

trait TB
  fun ref other(): None

interface I[A: #any*]
  fun ref take(g: G[A] ref): C iso^
  fun ref other(): None

trait T[X: #any*]
trait TE is (TA[C iso^] & T[C iso^])

type Both is (TE ref & TB ref)
type AliasOfTrait is TE ref

class Holder
  var field: (I[C iso^] ref | None) = None

  fun view() =>
    match field | let y: (TA[C iso] box & TB box) => None end

trait Two[X, Y]
trait Marker
interface Named
  fun name(): String
type Nine is (C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso, C iso)
type Four is (C iso, C iso, C iso, C iso)
trait First is (Two[Four, C ref] & TA[(Four, C iso)])
trait Second is (Two[Four, C val] & TA[(Four, C iso)])

primitive DiffersInEphemerality
  fun operand(x: (Both | None)) =>
    match x | let y: I[C iso] ref => None end

  fun pattern(x: (I[C iso^] ref | None)) =>
    match x | let y: (TA[C iso] ref & TB ref) => None end

  fun tuple_element(x: ((TA[C iso^] ref & TB ref), U8)) =>
    match x | (let y: I[C iso] ref, let n: U8) => None end

  fun two_intersections(x: ((TA[C iso^] ref & TB ref) | None)) =>
    match x | let y: (I[C iso] ref & TB ref) => None end

  fun operand_member(x: ((I[C iso^] ref & Marker ref) | None)) =>
    match x | let y: (TA[C iso] ref & TB ref) => None end

  fun param_operand[X: I[C iso^] ref](x: X) =>
    match x | let y: (TA[C iso] ref & TB ref) => None end

  fun param_pattern[X: I[C iso] ref](x: ((TA[C iso^] ref & TB ref) | None)) =>
    match x | let y: X => None end

  fun generic[X](x: ((TA[C iso^] ref & TB ref) | G[X])) =>
    match x | let y: I[C iso] ref => None end

primitive Other
  fun no_type_args(x: (I[C iso] ref | None)) =>
    match x | let y: (TE ref & TB ref) => None end

  fun as_written_together(x: (I[C iso] ref | None)) =>
    match x | let y: (TE ref & TB ref & Named ref) => None end

  fun beside_an_interface(x: ((T[C iso] ref & Named ref) | None)) =>
    match x | let y: (TE ref & Named ref) => None end

  fun alias_of_trait(x: (I[C iso] ref | None)) ? =>
    x as (AliasOfTrait & TB ref)

  fun alias_of_intersection(x: (I[C iso] ref | None)) ? =>
    x as (Both & Named ref)

  fun many_iso(x: ((Two[Nine, C ref] ref & Marker ref) | None)) =>
    match x | let y: (Two[Nine, C ref] ref & Marker ref) => None end

  fun many_iso_operand(
    x: ((Two[Nine, C ref] ref & Marker ref) | Two[Nine, C val] ref))
  =>
    match x | let y: Two[Nine, C val] ref => None end

  fun many_iso_pattern(x: (First ref | Second ref)) =>
    match x
    | let y: (Two[Four, C val] ref & TA[(Four, C iso)] ref) => None
    end

  fun many_iso_whole_pattern(
    x: (Two[Nine, C ref] ref | Two[Nine, C val] ref))
  =>
    match x | let y: (Two[Nine, C val] ref & Marker ref) => None end

  fun as_written(x: ((TA[C iso] ref & TB ref) | None)) =>
    match x | let y: I[C iso] ref => None end

actor Main
  new create(env: Env) => None
