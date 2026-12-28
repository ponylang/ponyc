class Object
  var a: U64
  var b: U64
  var c: U64 = 1
  new create(n: U64) => a = n; b = n

class Keeper
  var kept: (Object | None) = None

primitive Mix
  fun apply(keeper: Keeper, o: Object, n: U64, keep: Bool): U64 =>
    if keep then keeper.kept = o end
    (n * 31) + (n >> 3) + o.a

primitive Unmarked
  fun apply(keeper: Keeper, n: U64): U64 =>
    Mix(keeper, Object(n), n, false)
