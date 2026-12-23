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

  fun param[B: Any #read](x: B->A) => None

  fun right[B: Any #read](x: this->B->A) => None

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

trait _Viewer[V: Any #any, T: Any #read]
  fun view(x: (V^->T | None) = None) => None

class _NestedViewpoint[A: Any #read, B: Any iso, C: Any #read]
  is _Viewer[A->B, C]
  fun call() => view()
