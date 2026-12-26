actor \nodoc\ _OmittedArgument
  let _first: _Work = _FirstWork
  let _second: _Work = _SecondWork
  let _third: _Work = _ThirdWork
  let _kept: _Triple = _Triple(0)

  new create() =>
    _run(100_000)
    _convert(100_000)
    _keep_defaults(100_000)
    _apply_partially(100_000)

  be _run(n: U64) =>
    // Which method runs is known only when the program runs, and that method
    // has the default argument for `step`. Each one allocates far past the
    // collection threshold, and nothing else in this behavior allocates, so the
    // methods have to collect while they run. Each call is a statement of its
    // own, because a call that is a part of a larger expression doesn't
    // collect.
    let first = _first.count(_kept, n)
    let second = _second.count(_kept, n)
    if (first + second) != 0 then @pony_exitcode(143) end

  be _convert(n: U64) =>
    // The second class's method takes another type than the trait's, and the
    // third one's returns another type. A call that collects can't pass or
    // return those values as they are.
    let first = _first.last(_kept, n)
    if not (first is n) then @pony_exitcode(136) end
    let second = _second.last(_kept, n)
    if not (second is (n + 1)) then @pony_exitcode(137) end
    let third = _third.last(_kept, n)
    if not (third is (n + 2)) then @pony_exitcode(138) end

  be _keep_defaults(n: U64) =>
    // Only the call holds the objects that the default arguments make.
    let first = _first.keep(n)
    if not first then @pony_exitcode(141) end
    let second = _second.keep(n)
    if not second then @pony_exitcode(142) end

  be _apply_partially(n: U64) =>
    // The calls of the lambdas omit the arguments, and so do the lambdas' own
    // calls.
    let count = _first~count()
    let first = count(_kept, n)
    let count' = _second~count(where kept = _kept)
    let second = count'(n)
    if (first + second) != 0 then @pony_exitcode(144) end
    let keep = _first~keep()
    let kept = keep(n)
    if not kept then @pony_exitcode(145) end
    let keep' = _second~keep(where a = Array[U64].init(52, 8))
    let kept' = keep'(n)
    if not kept' then @pony_exitcode(146) end

primitive \nodoc\ _KeepDefaults
  fun apply(n: U64, a: Array[U64], b: Array[U64], first: U64): Bool =>
    // If a collection frees an array, a new one gets its memory. The optimizer
    // could move an array of a constant size to the stack.
    var i: U64 = 0
    while i < n do
      let array = Array[U64].init(0, (i % 8).usize() + 8)
      if array.size() == 0 then return false end
      i = i + 1
    end
    _is_filled(a, first) and _is_filled(b, first + 1)

  fun _is_filled(array: Array[U64], value: U64): Bool =>
    for v in array.values() do
      if v != value then return false end
    end
    array.size() == 8

class \nodoc\ _FirstWork is _Work
  new create() => None

  fun keep(
    n: U64,
    a: Array[U64] = Array[U64].init(42, 8),
    b: Array[U64] = Array[U64].init(43, 8))
    : Bool
  =>
    _KeepDefaults(n, a, b, 42)

  fun count(kept: _Triple, n: U64, step: U64 = 1): U64 =>
    var matches: U64 = 0
    var i: U64 = 0
    while i < n do
      i = i + step
      let triple = _Triple(i)
      if triple is kept then matches = matches + 1 end
    end
    matches

  fun last(kept: _Triple, n: U64, step: U64 = 1): (U64 | None) =>
    var i: U64 = 0
    while i < n do
      i = i + step
      let triple = _Triple(i)
      if triple is kept then return None end
    end
    i

class \nodoc\ _SecondWork is _Work
  new create() => None

  fun keep(
    n: U64,
    a: Array[U64] = Array[U64].init(52, 8),
    b: Array[U64] = Array[U64].init(53, 8))
    : Bool
  =>
    _KeepDefaults(n, a, b, 52)

  fun count(kept: _Triple, n: U64, step: U64 = 2): U64 =>
    var matches: U64 = 0
    var i: U64 = 0
    while i < n do
      i = i + step
      let triple = _Triple(i + 1)
      if triple is kept then matches = matches + 1 end
    end
    matches

  fun last(kept: (_Triple | None), n: (U64 | None), step: (U64 | None) = 2)
    : (U64 | None)
  =>
    var i: U64 = 1
    match (n, step)
    | (let n': U64, let step': U64) =>
      while i < n' do
        i = i + step'
        let triple = _Triple(i)
        if triple is kept then return 0 end
      end
    end
    i

class \nodoc\ _ThirdWork is _Work
  new create() => None

  fun keep(
    n: U64,
    a: Array[U64] = Array[U64].init(62, 8),
    b: Array[U64] = Array[U64].init(63, 8))
    : Bool
  =>
    _KeepDefaults(n, a, b, 62)

  fun count(kept: _Triple, n: U64, step: U64 = 3): U64 => 0

  fun last(kept: _Triple, n: U64, step: U64 = 2): U64 =>
    var i: U64 = 2
    while i < (n + 2) do
      i = i + step
      let triple = _Triple(i)
      if triple is kept then return 0 end
    end
    i
