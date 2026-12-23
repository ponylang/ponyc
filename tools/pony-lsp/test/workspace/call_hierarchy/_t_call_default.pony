class _TCallDefault
  fun f_leaves_out() =>
    f_default()
    f_default()

  fun f_default(n: U32 = _TDefaultValue.f_value()) => None

  fun f_writes() =>
    f_default(_TDefaultValue.f_value())

  fun f_last() =>
    _TDefaultValue.f_later()

primitive _TDefaultValue
  fun f_value(): U32 => 7

  fun f_later(n: U32 = 1 + 2) => None
