class Foo

type FooRef is Foo ref
type Either is (Foo ref | None)
type View[A: Foo #read] is A->Foo ref
type ViewOfAlias[A: Foo #read] is A->FooRef
type ViewOfUnion[A: Foo #read] is A->(Foo ref | None)
type NestedView[A: Foo #read, B: Foo #read] is A->B->(Foo ref | None)
type Moved[A: Foo iso, B: Any ref] is A^->B
type ViewOfAny[A: Foo #any] is A->Foo ref

trait Trait

class Types[
  R: Foo #read,
  S: Foo #send,
  T: Any tag,
  U: Any #any,
  I: Foo iso,
  M: Any ref]
  fun box types(
    nominal_ref: Foo ref,
    nominal_iso: Foo iso,
    nominal_trn: Foo trn,
    aliased_iso: Foo iso!,
    aliased_trn: Foo trn!,
    ephemeral_iso: Foo iso^,
    alias_ref: FooRef,
    parameter_read: R,
    parameter_any: U,
    parameter_tag: T,
    this_ref: this->Foo ref,
    this_val: this->Foo val,
    this_iso: this->Foo iso,
    this_alias: this->FooRef,
    view_alias: View[R],
    aliased_view_alias: View[R]!,
    read_ref: R->Foo ref,
    read_val: R->Foo val,
    chained_ref: this->R->Foo ref,
    chained_alias: this->R->FooRef,
    this_parameter: this->T,
    box_ref: box->Foo ref,
    varying: I^->M,
    aliased_varying: Moved[I, M]!,
    read_iso: R->Foo iso,
    read_send: R->S,
    either: Either,
    this_either: this->Either,
    union: (Foo ref | None),
    intersection: (Trait ref & Any ref),
    tuple: (Foo ref, Foo ref))
  =>
    None

actor Main
  new create(env: Env) =>
    None
