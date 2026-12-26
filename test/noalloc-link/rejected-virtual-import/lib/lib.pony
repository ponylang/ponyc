interface val Put
  fun put(n: U64): U64

primitive Zero
  fun put(n: U64): U64 => 0
primitive One
  fun put(n: U64): U64 => 1
primitive Two
  fun put(n: U64): U64 => 2
primitive Three
  fun put(n: U64): U64 => 3

primitive Stores
  fun put(n: U64): U64 =>
    let object' = Object(n)
    Keep.store(Kept, object', false)
    object'.n

primitive Forward
  fun apply(p: Put, n: U64): U64 => p.put(n)

class Object
  var n: U64
  new create(n': U64) => n = n'

class Kept
  var object': (Object | None) = None
  new create() => None

primitive Keep
  // LTO doesn't inline this one, but it can make a copy for `keep` = false.
  fun \noinline\ @store(kept: Kept, object': Object, keep: Bool) =>
    object'.n = object'.n + 1
    if keep then kept.object' = object' end

// Another caller, which isn't \noalloc\.
actor KeepOne
  let _kept: Kept = Kept
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be run() =>
    KeepAlways(_kept)
    _out.print(
      match _kept.object'
      | let o: Object => o.n.string()
      else "none"
      end)

primitive KeepAlways
  fun \noinline\ apply(kept: Kept) => Keep.store(kept, Object(3), true)
