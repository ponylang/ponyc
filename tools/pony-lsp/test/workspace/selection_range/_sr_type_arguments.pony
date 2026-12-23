class _SrTypeArguments
  fun last_type(): Array[Array[U32]] =>
    Array[Array[U32]]

  fun several_lines(): Array[U32] =>
    Array[
      U32
    ]

  fun inferred() =>
    let x = Array[U32]
    let y = _SrDefaults.same()
    for value in x.values() do
      value.string()
    end

  fun written_call() =>
    _SrDefaults.same[U8]()

primitive _SrDefaults
  fun same[A: Any val = String]() => None
