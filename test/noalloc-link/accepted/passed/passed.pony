class PassedBox
  var n: U64

  new create(n': U64) =>
    n = n'

class Keeper
  var kept: (PassedBox | None) = None

// Each method takes a new object from its caller. The object can only go to the
// stack if LTO inlines the method into the caller and then removes the uses of
// the object that can't run or do nothing.
primitive PassedMethods
  fun \noalloc\ take(a: (PassedBox, U64)): U64 =>
    a._1.n + a._2

  fun \noalloc\ take_nested(a: ((PassedBox, U64), (U64 | None))): U64 =>
    (let p, let q) = a
    p._1.n + p._2 + match q | let x: U64 => x else 0 end

  fun \noalloc\ give(b: PassedBox, k: U64): (PassedBox, U64) =>
    (b, k + b.n)

  fun \noalloc\ give_one(b: PassedBox, c: PassedBox, k: U64)
    : (PassedBox, U64)
  =>
    if k > 5 then (b, k + b.n) else (c, k * 3) end

  // No caller passes a `k` of 1.
  fun \noalloc\ keep(keeper: Keeper, b: PassedBox, k: U64): U64 =>
    if k == 1 then keeper.kept = b end
    b.n + k

  // The number in the tuple is never 3.
  fun \noalloc\ next(keeper: Keeper, t: (PassedBox, U8, U64))
    : (PassedBox, U8, U64)
  =>
    if t._2 == 3 then keeper.kept = t._1 end
    (t._1, if t._2 == 1 then 2 else 1 end, t._3 + t._1.n)

primitive PassedCalls
  fun \noalloc\ take(n: U64): U64 => _take(n)
  fun \noalloc\ take_nested(n: U64): U64 => _take_nested(n)
  fun \noalloc\ give(n: U64): U64 => _give(n)
  fun \noalloc\ give_one(n: U64): U64 => _give_one(n)
  fun \noalloc\ keep(keeper: Keeper, n: U64): U64 => _keep(keeper, n)
  fun \noalloc\ next(keeper: Keeper, n: U64): U64 => _next(keeper, n)

  // Nothing checks these, so LTO decides where to inline the calls in them.
  fun _take(n: U64): U64 =>
    PassedMethods.take((PassedBox(n), 3))

  fun _take_nested(n: U64): U64 =>
    PassedMethods.take_nested(((PassedBox(n), 3), n + 1))

  fun _give(n: U64): U64 =>
    (let b, let k) = PassedMethods.give(PassedBox(n), 3)
    b.n + k

  fun _give_one(n: U64): U64 =>
    (let b, let k) =
      PassedMethods.give_one(PassedBox(n), PassedBox(n + 1), n)
    b.n + k

  fun _keep(keeper: Keeper, n: U64): U64 =>
    if n != 1 then
      let b = PassedBox(n)
      if n == 7 then b.n = 3 end
      PassedMethods.keep(keeper, b, n)
    else
      1
    end

  fun _next(keeper: Keeper, n: U64): U64 =>
    var t = (PassedBox(n), U8(1), n)
    var i: U64 = 0
    while i < n do
      t = PassedMethods.next(keeper, t)
      i = i + 1
    end
    t._3
