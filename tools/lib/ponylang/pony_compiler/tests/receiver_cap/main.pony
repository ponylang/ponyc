class Foo

type FooRef is Foo ref
type Either is (Foo ref | None)
type View[A: Any #read] is A->Foo ref
type ViewOfAlias[A: Any #read] is A->FooRef
type ViewOfUnion[A: Any #read] is A->(Foo ref | None)
type NestedView[A: Any #read, B: Any #read] is A->B->(Foo ref | None)

trait Trait

class Types[R: Any #read, S: Any #send, T: Any tag, U: Any #any]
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
    tag_ref: T->Foo ref,
    send_ref: S->Foo ref,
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
