trait \nodoc\ _Through is _Donor
  """Another way to get _Donor's methods."""

trait \nodoc\ _Donor
  fun get(): U64 => U64(1) + 2
  fun mk(): _Donor val => object is (_Through & _Donor) end

class \nodoc\ _Holder is _Donor
  new create() => None
