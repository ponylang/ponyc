interface \nodoc\ _FunTagChurner
  fun tag churn(n: USize, len: USize): USize
  fun box check(seed: U64, len: USize): Bool

class \nodoc\ _FunTagClass is _FunTagChurner
  let _kept: Array[U64]

  new create(seed: U64, len: USize) =>
    _kept = Array[U64].init(seed, len)

  fun box check(seed: U64, len: USize): Bool =>
    try
      (_kept.size() == len) and (_kept(len - 1)? == seed)
    else
      false
    end

  fun tag churn(n: USize, len: USize): USize =>
    var total: USize = 0
    var i: USize = 0
    while i < n do
      let a = Array[U64].init(0, len)
      total = total + a.size()
      i = i + 1
    end
    // Keep `this` live past the loop so the collecting copy roots it as `tag`
    // while the caller traces the same object as `ref`, `val`, or `box`.
    if (digestof this) == 0 then total = total + 1 end
    total

  fun tag rec(n: USize, len: USize): USize =>
    if n == 0 then return 0 end
    if n == 16 then @pony_triggergc(@pony_ctx()) end
    let s = Array[U64].init(0, len).size()
    let r = rec(n - 1, len)
    if (digestof this) == 0 then return s + r + 1 end
    s + r

primitive \nodoc\ _FunTagPrimitive
  fun tag churn(n: USize, len: USize): USize =>
    var total: USize = 0
    var i: USize = 0
    while i < n do
      let a = Array[U64].init(0, len)
      total = total + a.size()
      i = i + 1
    end
    total
