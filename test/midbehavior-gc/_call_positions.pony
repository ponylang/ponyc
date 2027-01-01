class \nodoc\ _Disposable
  let size: U64

  new create(size': U64) =>
    size = size'

  fun dispose() =>
    None

class \nodoc\ _Requests
  """
  Each method requests a collection and then polls, except for the first call of
  `only_first`. The new arrays can reuse the memory of an array that the
  collection frees by mistake.
  """
  let _length: USize
  var _last: Array[U64] = Array[U64]
  var calls: U64 = 0

  new create(length: USize) =>
    _length = length

  fun \noinline\ ref count(): U64 =>
    @pony_triggergc(@pony_ctx())
    var i: U64 = 0
    while i < 16 do
      _last = Array[U64].init(99, _length)
      i = i + 1
    end
    calls = calls + 1
    i

  fun \noinline\ ref yes(): Bool =>
    count() == 16

  fun \noinline\ ref no(): Bool =>
    count() != 16

  fun \noinline\ ref only_first(): Bool =>
    """
    The first call doesn't request a collection. Each later call does.
    """
    calls = calls + 1
    if calls == 1 then true else no() end

  fun \noinline\ ref array(): Array[U64] =>
    Array[U64].init(count(), _length)

  fun \noinline\ ref add_to(array': Array[U64]): U64 =>
    count() + array'.size().u64()

struct \nodoc\ _NotTraced
  let value: U64

  new create(value': U64 = 1) =>
    value = value'

actor \nodoc\ _CallPositions
  """
  Each behavior makes a call that requests a collection, or runs a loop that
  does. The behaviors differ in where the call or the loop is. The heap must be
  swept during each of them except `_untraceable_argument`. `kept`, which each
  one reads at its end, must stay as it is.

  cmake/RunMidbehaviorGC.cmake has the names of the behaviors, in the order in
  which `create` calls them.
  """
  // The array length is read from a field so that the optimizer can't treat it
  // as a constant or move the arrays to the stack.
  var _length: USize = 64
  var _last: Array[U64] = Array[U64]

  new create() =>
    _elseif(6)
    _elseif_else(6)
    _elseif_loop(6)
    _elseif_condition(6)
    _iftype()
    _with()
    _with_loop()
    _return(6)
    _break()
    _tuple()
    _tuple_second()
    _receiver()
    _receiver_object()
    _left()
    _right()
    _second_argument()
    _object_arguments()
    _not()
    _if_condition()
    _while_condition()
    _while_condition_again()
    _repeat_condition()
    _guard(6)
    _guard_small_number(6)
    _match_operand()
    _after_consume(recover Array[U64].init(7, 64) end)
    _loop_after_consume(recover Array[U64].init(7, 64) end)
    _unassigned()
    _after_for()
    _in_for()
    _after_with()
    _after_destructure()
    _after_array_literal()
    _after_destructuring_for()
    _array_argument()
    _chain()
    _chain_value()
    _try_body()
    _then_clause()
    _identity()
    _consumed_isos()
    _chain_of_an_iso()
    _recursion_with_a_struct()
    _untraceable_argument()

  fun _kept(): Array[U64] =>
    Array[U64].init(7, _length)

  // A loop here would poll, and could sweep the heap after a call that didn't.
  fun _check(kept: Array[U64], total: U64, expected: U64) =>
    try
      if (kept(_length - 1)? != 7) or (total != expected) then
        @pony_exitcode(170)
      end
    else
      @pony_exitcode(174)
    end

  fun _two(a: U64, b: U64): U64 =>
    a + b

  fun \noinline\ _three(a: Array[U64], b: Array[U64], c: U64): U64 =>
    try a(_length - 1)? + b(_length - 1)? + c else 0 end

  fun ref _count_if[A: Any val](requests: _Requests): U64 =>
    iftype A <: U8 then
      requests.count()
    else
      0
    end

  fun ref _return_count(requests: _Requests, n: U64): U64 =>
    if n > 0 then
      return requests.count()
    end
    0

  be _elseif(n: U64) =>
    let kept = _kept()
    var total: U64 = 0
    if n == 0 then
      total = 1
    elseif n == 6 then
      total = _Requests(_length).count()
    end
    _check(kept, total, 16)

  be _elseif_else(n: U64) =>
    let kept = _kept()
    let total =
      if n == 0 then
        U64(1)
      elseif n == 1 then
        U64(2)
      else
        _Requests(_length).count()
      end
    _check(kept, total, 16)

  be _elseif_loop(n: U64) =>
    let kept = _kept()
    var i: U64 = 0
    if n == 0 then
      i = 1
    elseif n == 6 then
      while i < 16 do
        if i == 0 then @pony_triggergc(@pony_ctx()) end
        _last = Array[U64].init(99, _length)
        i = i + 1
      end
    end
    _check(kept, i, 16)

  be _elseif_condition(n: U64) =>
    let kept = _kept()
    var total: U64 = 0
    if n == 0 then
      total = 1
    elseif _Requests(_length).yes() then
      total = 2
    end
    _check(kept, total, 2)

  be _iftype() =>
    let kept = _kept()
    let total = _count_if[U8](_Requests(_length))
    _check(kept, total, 16)

  be _with() =>
    let kept = _kept()
    var total: U64 = 0
    with disposable = _Disposable(1) do
      total = _Requests(_length).count() + disposable.size
    end
    _check(kept, total, 17)

  be _with_loop() =>
    let kept = _kept()
    var i: U64 = 0
    with disposable = _Disposable(1) do
      while i < 16 do
        if i == 0 then @pony_triggergc(@pony_ctx()) end
        _last = Array[U64].init(99, _length)
        i = i + 1
      end
      i = i + disposable.size
    end
    _check(kept, i, 17)

  be _return(n: U64) =>
    let kept = _kept()
    let total = _return_count(_Requests(_length), n)
    _check(kept, total, 16)

  be _break() =>
    let kept = _kept()
    let requests = _Requests(_length)
    let total = while true do break requests.count() else 0 end
    _check(kept, total, 16)

  be _tuple() =>
    let kept = _kept()
    (let total: U64, let one: U64) = (_Requests(_length).count(), 1)
    _check(kept, total + one, 17)

  be _tuple_second() =>
    let kept = _kept()
    (let first: Array[U64], let total: U64) =
      (Array[U64].init(3, _length), _Requests(_length).count())
    try
      _check(kept, total + first(_length - 1)?, 19)
    else
      @pony_exitcode(171)
    end

  be _receiver() =>
    let kept = _kept()
    let total = _Requests(_length).count().max(1)
    _check(kept, total, 16)

  be _receiver_object() =>
    let kept = _kept()
    let total = _Requests(_length).array().size().u64()
    _check(kept, total, _length.u64())

  be _left() =>
    let kept = _kept()
    let total = _Requests(_length).count() + 1
    _check(kept, total, 17)

  be _right() =>
    let kept = _kept()
    let total = 1 + _Requests(_length).count()
    _check(kept, total, 17)

  be _second_argument() =>
    let kept = _kept()
    let total = _two(1, _Requests(_length).count())
    _check(kept, total, 17)

  be _object_arguments() =>
    let kept = _kept()
    let requests = _Requests(_length)
    let total =
      _three(Array[U64].init(3, _length), requests.array(), requests.count())
    _check(kept, total, 35)

  be _not() =>
    let kept = _kept()
    let total: U64 = if not _Requests(_length).yes() then 1 else 2 end
    _check(kept, total, 2)

  be _if_condition() =>
    let kept = _kept()
    let total: U64 = if _Requests(_length).yes() then 1 else 2 end
    _check(kept, total, 1)

  be _while_condition() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    while requests.no() do
      total = total + 1
    end
    _check(kept, total, 0)

  // The body of a loop polls, so it must not run after the request.
  be _while_condition_again() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    while requests.only_first() do
      total = total + 1
    end
    _check(kept, total, 1)

  be _repeat_condition() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    repeat
      total = total + 1
    until requests.yes() end
    _check(kept, total, 1)

  be _guard(n: U64) =>
    let kept = _kept()
    let requests = _Requests(_length)
    let total =
      match n
      | let x: U64 if requests.yes() => x
      else
        0
      end
    _check(kept, total, 6)

  be _guard_small_number(n: (U8 | Array[U64] val)) =>
    let kept = _kept()
    let requests = _Requests(_length)
    let total =
      match n
      | let x: U8 if requests.yes() => x.u64()
      else
        0
      end
    _check(kept, total, 6)

  be _match_operand() =>
    let kept = _kept()
    let total: U64 =
      match _Requests(_length).count()
      | 16 => 1
      else
        2
      end
    _check(kept, total, 1)

  be _after_consume(array: Array[U64] iso) =>
    let kept: Array[U64] ref = consume array
    let total = _Requests(_length).count()
    _check(kept, total, 16)

  be _loop_after_consume(array: Array[U64] iso) =>
    let kept: Array[U64] ref = consume array
    var i: U64 = 0
    while i < 16 do
      if i == 0 then @pony_triggergc(@pony_ctx()) end
      _last = Array[U64].init(99, _length)
      i = i + 1
    end
    _check(kept, i, 16)

  be _unassigned() =>
    let kept = _kept()
    var later: Array[U64]
    let total = _Requests(_length).count()
    later = Array[U64].init(total, _length)
    try
      _check(kept, later(_length - 1)?, 16)
    else
      @pony_exitcode(172)
    end

  be _after_for() =>
    let kept = _kept()
    var total: U64 = 0
    for i in [as U64: 1; 2; 3].values() do
      total = total + i
    end
    total = total + _Requests(_length).count()
    _check(kept, total, 22)

  // With a second element, the loop would poll again after the request.
  be _in_for() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    for i in [as U64: 1].values() do
      total = total + i + requests.count()
    end
    _check(kept, total, 17)

  be _after_with() =>
    let kept = _kept()
    var total: U64 = 0
    with disposable = _Disposable(1) do
      total = disposable.size
    end
    total = total + _Requests(_length).count()
    _check(kept, total, 17)

  be _after_destructure() =>
    (let kept, let other) = (_kept(), _kept())
    let total = _Requests(_length).count()
    _check(kept, total, 16)
    _check(other, total, 16)

  be _after_array_literal() =>
    let kept = _kept()
    let literal: Array[U64] = [1; 2; 3]
    let total = _Requests(_length).count()
    try
      _check(kept, total + literal(2)?, 19)
    else
      @pony_exitcode(173)
    end

  be _after_destructuring_for() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    for (i, j) in [as (U64, U64): (1, 2)].values() do
      total = total + i + j + requests.count()
    end
    _check(kept, total, 19)

  be _array_argument() =>
    let kept = _kept()
    let total = _Requests(_length).add_to([1; 2])
    _check(kept, total, 18)

  be _chain() =>
    let kept = _kept()
    let requests = _Requests(_length)
    requests .> count()
    _check(kept, requests.calls, 1)

  be _chain_value() =>
    let kept = _kept()
    let total = _Requests(_length) .> count().calls
    _check(kept, total, 1)

  be _try_body() =>
    let kept = _kept()
    let requests = _Requests(_length)
    let total =
      try
        if kept.size() == 0 then error end
        requests.count()
      else
        0
      then
        kept.size()
      end
    _check(kept, total, 16)

  be _then_clause() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = 0
    try
      if kept.size() == 0 then error end
    then
      total = requests.count()
    end
    _check(kept, total, 16)

  be _identity() =>
    let kept = _kept()
    let total: U64 = if kept is _Requests(_length).array() then 1 else 2 end
    _check(kept, total, 2)

  // The collector can't trace a struct, so the calls in the second argument
  // don't collect.
  be _untraceable_argument() =>
    let kept = _kept()
    let requests = _Requests(_length)
    var total: U64 = _second(_NotTraced, _counts(0).count(requests))
    total = total + _second(_NotTraced, _counts(1).count(requests))
    total = total + _second(_NotTraced, _counts(2).count(requests))
    _check(kept, total, 48)

  // The actor still owns both objects during the call of `count`.
  be _consumed_isos() =>
    let kept = _kept()
    let array: Array[U64] iso = recover Array[U64].init(3, _length) end
    let requests: _Requests iso = recover _Requests(_length) end
    let total =
      _take(
        consume requests,
        consume array,
        _Requests(_length).count())
    _check(kept, total, 49)

  // The actor still owns both objects during both calls of `count`.
  be _chain_of_an_iso() =>
    let kept = _kept()
    let array: Array[U64] iso = recover Array[U64].init(3, _length) end
    let requests: _Requests iso = recover _Requests(_length) end
    let total =
      _take(
        (consume requests) .> count() .> count(),
        (consume array) .> reverse_in_place(),
        16)
    _check(kept, total, 51)

  // Each level needs its struct after the recursive call, and the collector
  // can't trace a struct. So only the outermost level collects, at its end.
  be _recursion_with_a_struct() =>
    let kept = _kept()
    _check(kept, _recurse(16), 136)

  fun \noinline\ _recurse(n: U64): U64 =>
    if n == 16 then @pony_triggergc(@pony_ctx()) end
    if n == 0 then
      Array[U64].init(0, _length).size().u64() - _length.u64()
    else
      _add(_NotTraced(n), _recurse(n - 1))
    end

  fun \noinline\ _add(not_traced: _NotTraced, n: U64): U64 =>
    not_traced.value + n

  fun \noinline\ _take(requests: _Requests iso, array: Array[U64] iso, n: U64)
    : U64
  =>
    let array': Array[U64] ref = consume array
    try requests.calls + array'(_length - 1)? + n + 30 else 0 end

  fun \noinline\ _counts(n: U64): _Counts =>
    match n
    | 0 => _CountsOnce
    | 1 => _CountsTwice
    else
      _CountsNothing
    end

  fun \noinline\ _second(first: _NotTraced, n: U64): U64 => n
