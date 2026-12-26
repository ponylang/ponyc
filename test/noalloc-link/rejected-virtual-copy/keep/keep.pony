class Object
  var n: U64
  new create(n': U64) => n = n'

class Kept
  var object': (Object | None) = None
  new create() => None

primitive Keep
  fun \noinline\ @store(kept: Kept, object': Object, keep: Bool) =>
    object'.n = object'.n + 1
    if keep then kept.object' = object' end
