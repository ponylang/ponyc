// Each pattern provides the operand except for a ^ in a type argument. An
// object can be held as a type that it has only in the other form, so it can
// reach the pattern.
//
// The capabilities decide when the pattern has no type arguments and isn't an
// interface: each object that it takes has the pattern's type. Any other
// pattern is an error, because the object can have only the other form of it.
// That includes GenericClass[U8], which has no other form.
class C

class G[X: #any*]
  new create() => None

trait T[X: #any*]

interface I[X: #any*]
  fun tag i(x: G[X])

class ClassEph is T[C iso^]
class ClassPlain is T[C iso]
trait Pair[X: #any*, Y]
class ClassPair is Pair[C iso^, U8]
trait TraitEph is T[C iso^]
class ClassFits
  fun tag i(x: G[C iso^]) => None

class GenericClass[X: #any*] is T[C iso^]
trait GenericTrait[X] is T[C iso^]
class GenericFits[X]
  fun tag i(x: G[C iso^]) => None

interface Interface
  fun tag i(x: G[C iso^])
  fun tag other()

interface GenericInterface[X]
  fun tag i(x: G[C iso^])
  fun tag other()

trait Both[X] is (T[X] & I[C iso^])

class PlainClass[X] is T[C iso]
trait PlainTrait[X] is T[C iso]

primitive Accepted
  fun class_eph(x: T[C iso]) =>
    match x | let y: ClassEph => None end

  fun class_plain(x: T[C iso^]) =>
    match x | let y: ClassPlain => None end

  fun trait_eph(x: (T[C iso] | None)) =>
    match x | let y: TraitEph => None end

  fun interface_operand(x: (I[C iso] | None)) =>
    match x | let y: ClassFits => None end

  fun beside_type_param[A](x: (Pair[C iso, A] | None)) =>
    match x | let y: ClassPair => None end

primitive Rejected
  fun class_cap(x: (T[C iso] tag | ClassEph)) =>
    match x | let y: ClassEph => None end

  fun trait_cap(x: (T[C iso^] box | None)) =>
    match x | let y: ClassPlain => None end

  fun generic_class(x: (T[C iso] | None)) =>
    match x | let y: GenericClass[C iso^] => None end

  fun generic_class_without_form(x: (T[C iso] | None)) =>
    match x | let y: GenericClass[U8] => None end

  fun generic_class_in_union(x: (T[C iso] | GenericClass[C iso^])) =>
    match x | let y: GenericClass[C iso^] => None end

  fun generic_trait(x: (T[C iso] | None)) =>
    match x | let y: GenericTrait[C iso!] => None end

  fun generic_fits(x: (I[C iso] | None)) =>
    match x | let y: GenericFits[C iso] => None end

  fun interface_pattern(x: (I[C iso] | None)) =>
    match x | let y: Interface => None end

  fun generic_interface(x: (I[C iso] | None)) =>
    match x | let y: GenericInterface[U8] => None end

  fun trait_with_interface(x: (I[C iso] | None)) =>
    match x | let y: Both[C iso!] => None end

  fun ephemeral_operand(x: (T[C iso^] | None)) =>
    match x | let y: PlainClass[U8] => None end

  fun ephemeral_operand_trait(x: (T[C iso^] | None)) =>
    match x | let y: PlainTrait[C iso!] => None end

  fun tuple_element(x: (T[C iso], U8)) =>
    match x | (let y: GenericClass[C iso], let n: U8) => None end

primitive AsInterface
  fun apply(x: (I[C iso] | None)) ? =>
    x as Interface

actor Main
  new create(env: Env) => None
