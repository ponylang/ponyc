class _TCallInferred
  fun f_inferred() =>
    let x = _TCallLater.f_later()

class _TCallInferredVar
  fun f_var() =>
    var x = _TCallLater.f_later()

class _TCallInferredGeneric
  fun f_generic(later: _TCallLaterGeneric[U8]) =>
    let x = later.f_union()

class _TCallInferredTuple
  fun f_tuple() =>
    (let x, let y) = (_TCallLater.f_later(), U8(1))

class _TCallInferredArguments
  fun f_arguments() =>
    _TCallLater.f_same(_TCallLater.f_later())

class _TCallInferredArray
  fun f_array() =>
    let x = [_TCallLater.f_later()]

class _TCallDefaultArgument
  fun f_default(later: _TCallLaterDefault[U8]) =>
    None

class _TCallEmptyString
  fun f_empty(): String =>
    ""

primitive _TCallLater
  fun f_later(): U32 => 1
  fun f_same[A: Any val](a: A): A => a

class _TCallLaterGeneric[A: Any val]
  fun f_union(): (A | None) => None

class _TCallLaterDefault[A: Any val, B: Any val = String]
  fun f_text(): String => "text"
