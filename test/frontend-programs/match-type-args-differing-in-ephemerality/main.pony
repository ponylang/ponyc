// The compiler doesn't tell a G[C iso] from a G[C iso^] in a match yet
// (ponylang/ponyc#8005).
// With a pattern that takes one as the other, a program could get two iso
// references to one object.
class C

class G[X: #any*]
  new create() => None

actor A[X: #any*]
  new create() => None

primitive R[X: #any*]

trait T[X: #any*]

class K[X: #any*] is T[X]
  new create() => None

interface J[X: #any*]
  fun j(x: G[X]): None

class M[X]
  new create() => None
  fun j(x: G[X]): None => None

type Iso is C iso^
type Rec is (C iso^ | G[Rec])

primitive P
  fun class_iso(x: G[C iso]) =>
    match x | let y: G[C iso^] => None end

  fun class_trn(x: (G[C trn^] | None)) =>
    match x | let y: G[C trn] => None end

  fun actor_type(x: (A[C iso] | None)) =>
    match x | let y: A[C iso^] => None end

  fun primitive_type(x: (R[C iso] | None)) =>
    match x | let y: R[C iso^] => None end

  fun nested_in_alias(x: (G[G[Iso]] | None)) =>
    match x | let y: G[G[C iso]] => None end

  fun trait_with_trait(x: (T[C iso] | None)) =>
    match x | let y: T[C iso^] => None end

  fun trait_with_class(x: (T[C iso] | None)) =>
    match x | let y: K[C iso^] => None end

  fun class_with_trait(x: (K[C iso] | None)) =>
    match x | let y: T[C iso^] => None end

  fun class_with_interface(x: (M[C iso] | None)) =>
    match x | let y: J[C iso^] => None end

  fun interface_with_interface(x: (J[C iso] | None)) =>
    match x | let y: J[C iso^] => None end

  fun interface_with_class(x: (J[C iso^] | None)) =>
    match x | let y: M[C iso] => None end

  fun recursive_alias(x: (G[Rec] | None)) =>
    match x | let y: G[(C iso | G[Rec])] => None end

  fun union_arg(x: (G[(C iso^ | U8)] | None)) =>
    match x | let y: G[(C iso | U8)] => None end

  fun tuple_arg(x: (G[(C iso^, U8)] | None)) =>
    match x | let y: G[(C iso, U8)] => None end

  fun operand_has_both(x: (G[C iso] | G[C iso^])) =>
    match x | let y: G[C iso^] => None end

  fun tuple_element(x: (G[C iso], U8)) =>
    match x | (let y: G[C iso^], let n: U8) => None end

actor Main
  new create(env: Env) => None
