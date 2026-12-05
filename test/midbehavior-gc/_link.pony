class \nodoc\ _Link
  let value: U64
  let payload: Array[U64]
  let next: (_Link | None)

  new create(value': U64, length: USize, next': (_Link | None)) =>
    value = value'
    payload = Array[U64].init(value', length)
    next = next'

  fun ref next_or_self(): _Link =>
    match next
    | let link: _Link => link
    else this
    end
