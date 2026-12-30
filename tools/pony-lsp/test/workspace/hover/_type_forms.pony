type _Text is String iso

class _TypeForms[A]
  """
  Viewpoint types, capability sets, `^`, `!`, partial methods, default values,
  and guards.
  """
  var _a: A

  new create(a: A) => _a = consume a

  fun get(): this->A => _a

  fun with_box(x: box->A) => None

  fun param[B: String #read](x: B->A) => None

  fun right[B: String #read](x: this->B->A) => None

  fun sets[B: Any #send, C: Any #share, D: Any #alias, E: Any #any]() => None

  fun ephemeral(a: A): (A^ | String iso^) => consume a

  fun ephemeral_alias(x: _Text): _Text^ => consume x

  fun alias(x: A!, y: String iso!) => None

  fun partial(): this->A ? => error

  new partial_create() ? => error

  fun local(a: A) =>
    let text = recover iso String end
    let same = a

  fun lambda(f: {(this->A!): A^} box) => None

  fun @bare() => None

  fun defaults[B: Any #share = String](x: U32 = 1 + 2, y: String = "a, b") =>
    None

  fun guarded[B: Any val, C: Any val](): U8 ? => error

  fun guarded[B: Any val, C: Any val](): U8 iftype B <: U8 and C <: U16 ? =>
    error

  fun guarded[B: Any val, C: Any val](): U8 iftype B <: U16 or B <: U32 ? =>
    error

  fun call_guarded() ? => guarded[U8, U8]()?

class _TypeDefaults[A: Any #share = String, B = U8]

trait _Viewer[V: String #read, T: Any #read]
  fun view(x: (V^->T | None) = None) => None

class _NestedViewpoint[A: String #read, B: String #read, C: Any #read]
  is _Viewer[A->B, C]
  fun call() => view()

trait _Modified[V: Any #any]
  fun alias(x: (V! | None) = None) => None
  fun ephemeral(): V^ ? => error
  fun view(x: (box->V! | None) = None) => None

class _ModifiedViewpoint[A: String trn, B: Any #read] is _Modified[A->B]
  fun call_alias() => alias()
  fun call_ephemeral() ? => ephemeral()?
  fun call_view() => view()
  fun local(x: A->B) =>
    let y = x

class _Item

class _Cell[A]
  var item: A

  new create(a: A) =>
    item = consume a

primitive _AliasedTwice
  fun apply[A: _Item trn](cell: _Cell[A] iso) =>
    let once = (consume cell).item
    let twice = once

class _EphemeralSets[A: Any #send*, B: Any #any*]
  fun alias(x: A!, y: (B! | None)): Array[A!] => Array[A!]

  fun ephemeral(x: {(): B^}) => None

  fun direct(): (B^ | None) ? => error

class _SetsWithoutAType[A: #send, B: (_Item #any & #share), C: #any]
  new create() => None

primitive _AnyStar[A: #any*]

primitive _NarrowedBySet
  fun ephemeral[A: #any*]() =>
    iftype A <: #send^ then _AnyStar[A] end

  fun plain[A: #any*]() =>
    iftype A <: #share then _AnyStar[A] end

class _ExplicitCapability[A: Any #any, B: Any val]
  fun written(x: A val, y: B): B tag ? => error

  fun ephemeral(x: B val, y: Array[A tag]): A iso^ ? => error

class _DispatchThisItem
  let _s: String ref = String
  fun box get(): this->String ref => _s
  fun box take(f: {(this->String ref)} val) => None

class _DispatchThis
  fun box dot_and_chain(
    x: (this->_DispatchThisItem ref | _DispatchThisItem val))
  =>
    let direct = x.get()
    x.>take({(s) => None })
