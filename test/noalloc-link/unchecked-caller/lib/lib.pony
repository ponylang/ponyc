class Object
  var a: U64
  var b: U64
  new create(n: U64) => a = n; b = n

class Keeper
  var kept: (Object | None) = None

// Big enough that LTO doesn't inline it into code that rarely runs.
primitive Mix
  fun apply(keeper: Keeper, o: Object, n: U64, keep: Bool): U64 =>
    if keep then keeper.kept = o end
    var x = n
    x = (x * 31) + (n >> 3)
    x = (x * 37) + (n >> 5)
    x = (x * 41) + (n >> 7)
    x = (x * 43) + (n >> 11)
    x = (x * 45) + (n >> 12)
    x = (x * 47) + (n >> 13)
    x = (x * 49) + (n >> 14)
    x = (x * 51) + (n >> 15)
    x = (x * 53) + (n >> 16)
    x = (x * 55) + (n >> 17)
    x = (x * 57) + (n >> 18)
    x = (x * 59) + (n >> 19)
    x = (x * 61) + (n >> 20)
    x = (x * 63) + (n >> 21)
    x = (x * 65) + (n >> 22)
    x = (x * 67) + (n >> 23)
    x = (x * 69) + (n >> 24)
    x
