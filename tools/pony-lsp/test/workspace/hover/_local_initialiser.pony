class _LocalInitialiser
  let _text: String ref = String

  fun box from_field(): USize =>
    let text = _text
    text.size()

  fun box from_as(value: (_LocalInitialiser | None)): USize ? =>
    (value as _LocalInitialiser).from_field()

  fun box from_for(values: Array[_LocalInitialiser]) =>
    for each in values.values() do each.from_field() end
