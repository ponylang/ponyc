type _Text is String iso

class _TypeForms[A]
  """
  Viewpoint types, capability sets, `^`, `!`, and partial methods.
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

trait _Viewer[V: Any #any, T: Any #read]
  fun view(x: (V^->T | None) = None) => None

class _NestedViewpoint[A: Any #read, B: Any iso, C: Any #read]
  is _Viewer[A->B, C]
  fun call() => view()
