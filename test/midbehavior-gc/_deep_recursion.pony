// pony-lint: off style/file-naming
// pony-lint: on style/file-naming
use @memcmp[I32](dst: Pointer[None] tag, src: Pointer[None] tag, len: USize)

actor \nodoc\ _DeepRecursion
  """
  Most of these behaviors recurse deeper than the stack allows if each level
  keeps a stack frame. After its recursive call, each method does nothing,
  returns a value that it already has, or does something that the optimizer can
  do in a loop. `return_this_often` and `return_this_or_another` recurse a few
  levels many times, and check that the object that comes back stays alive.
  """
  embed _chains: Array[_Chain] = Array[_Chain]
  embed _links: Array[_LastReturnsAnother] = Array[_LastReturnsAnother]

  be count(depth: USize) =>
    let counter = _Counter
    let total = counter.count(depth, 0)
    if total != depth then @pony_exitcode(107) end

  be return_nothing(depth: USize) =>
    let counter = _Counter
    counter.count_down(depth)
    if counter.calls != depth then @pony_exitcode(108) end

  be build(depth: USize) =>
    var list: (_CountedLink | None) = _BuildCountedList(depth, None)
    var length: USize = 0
    while true do
      match \exhaustive\ list
      | let link: _CountedLink =>
        if link.value != length then @pony_exitcode(109) end
        length = length + 1
        list = link.next
      | None => break
      end
    end
    if length != depth then @pony_exitcode(110) end

  be after_another_call(depth: USize) =>
    let counter = _Counter
    let total = counter.count_after_call(depth, 0)
    if total != depth then @pony_exitcode(111) end

  be dispatch(depth: USize) =>
    let last = _StepAgain.step(depth, _StepAgain, _StepLast)
    if last != 42 then @pony_exitcode(112) end

  be dispatch_with_default(depth: USize) =>
    // Each class's own default argument runs.
    let last = _OmitsAgain.few(depth, _OmitsAgain, _OmitsLast)
    if last != 42 then @pony_exitcode(134) end

  be dispatch_with_more_defaults(depth: USize) =>
    // On x86-64, the arguments that the call has are all in registers, and with
    // the default arguments they aren't.
    let last = _OmitsAgain.many(depth, _OmitsAgain, _OmitsLast)
    if last != 42 then @pony_exitcode(135) end

  be inherited_with_default(depth: USize) =>
    // The trait's methods call themselves on the class, whose own default
    // arguments run.
    let walked = _Inherits.walk(depth)
    if walked != 42 then @pony_exitcode(139) end
    let counted = _Inherits.counted(depth)
    if counted != depth then @pony_exitcode(140) end

  be fewer_parameters(depth: USize) =>
    // The method that runs has a parameter that the interface's doesn't have.
    let last = _FewerSteps().again(_depth_with_more_parameters(depth))
    if last != 42 then @pony_exitcode(198) end

  be collecting_default(depth: USize) =>
    // Each level's default argument can collect, before the next level starts.
    let last =
      _CollectingDefaults().next_level(_depth_with_more_parameters(depth))
    if last != 42 then @pony_exitcode(199) end

  fun _depth_with_more_parameters(depth: USize): USize =>
    // On i386, no argument is in a register. So a collecting dispatch can't
    // jump to a method with more parameters than the interface's. It calls the
    // ordinary method, which doesn't collect and can overflow the stack. So on
    // i386, this function makes the garbage and returns a small depth, because
    // RunMidbehaviorGC.cmake requires a sweep during the behavior.
    ifdef x86 and ilp32 then
      _Churn(10_000) + 1_000
    else
      depth
    end

  be apply_with_default(depth: USize) =>
    // Each step calls the lambda of a partial application without `step`.
    let applies: _Applies = _Applies
    applies.setup()
    let last = applies.go(depth where applies = applies)
    if last != 42 then @pony_exitcode(147) end

  be return_call(depth: USize) =>
    let counter = _ReturnsCalls
    let total = counter.count(depth, 0)
    if total != depth then @pony_exitcode(127) end

  be return_call_then_read(depth: USize) =>
    let counter = _ReturnsCalls
    let total = counter.count_and_check(depth)
    if (total != depth) or not counter.checked then @pony_exitcode(128) end

  be return_loop_then_read(times: USize) =>
    let counter = _ReturnsCalls
    let total = counter.loop_and_check(times)
    if (total != times) or not counter.checked then @pony_exitcode(129) end

  be return_this(depth: USize) =>
    let deep = _Chain(1).extend(depth)
    if not deep.is_complete(depth) then @pony_exitcode(113) end

  be return_parameter(depth: USize) =>
    let filled = _Fills(depth, Array[U8].init(1, 64))
    try
      if (filled.size() != 64) or (filled(0)? != 1) then @pony_exitcode(116) end
    else
      @pony_exitcode(117)
    end

  be keep_an_object(depth: USize) =>
    let last = _TakesTurns.first(depth, depth)
    if last != (depth + 1) then @pony_exitcode(118) end

  be return_none_in_turns(depth: USize) =>
    let turns = _NoneInTurns
    turns.first(depth)
    if turns.calls != (depth + 1) then @pony_exitcode(122) end

  be maybe_return_none(times: USize) =>
    var i: USize = 0
    while i < times do
      let has_name = (i % 2) == 0
      let named: _MaybeName = if has_name then _HasName else _HasNoName end
      let name = named.name(i % 5)
      if (name is None) == has_name then @pony_exitcode(123) end
      i = i + 1
    end

  be maybe_return_none_deep(depth: USize) =>
    let named: _MaybeName = if depth > 1 then _HasNoName else _HasName end
    let name = named.name(depth)
    if name isnt None then @pony_exitcode(124) end

  be call_in_loop_else(depth: USize) =>
    let last = _CannotJump.in_loop_else(depth)
    if last != 42 then @pony_exitcode(119) end

  be more_arguments(depth: USize) =>
    let sum = _CannotJump.few(depth, 1, 2, 3)
    if sum != 6 then @pony_exitcode(120) end

  be return_a_local(depth: USize) =>
    let array = _CannotJump.make(depth)
    try
      if (array.size() != 1) or (array(0)? != (depth % 8).u8()) then
        @pony_exitcode(125)
      end
    else
      @pony_exitcode(126)
    end

  be pass_on_counted(depth: USize) =>
    let levels = _CannotJump.counted(depth)
    if levels != depth then @pony_exitcode(132) end

  be pass_on_matched(depth: USize) =>
    let last = _CannotJump.matched(depth)
    if last != 42 then @pony_exitcode(133) end

  be pass_on_chosen(depth: USize) =>
    let first = _CannotJump.chosen(depth)
    if first != 42 then @pony_exitcode(175) end

  be pass_on_converted(depth: USize) =>
    let converted = _CannotJump.converted(depth)
    if converted != 42 then @pony_exitcode(176) end

  be pass_on_matched_bool(depth: USize) =>
    if not _CannotJump.matched_bool(depth) then @pony_exitcode(177) end

  be pass_on_guarded(depth: USize) =>
    if not _CannotJump.guarded(depth) then @pony_exitcode(178) end

  be pass_on_counted_in_turns(depth: USize) =>
    let levels = _CannotJump.counted_in_turns(depth)
    if levels != depth then @pony_exitcode(179) end

  be pass_on_matched_in_turns(depth: USize) =>
    if not _CannotJump.matched_in_turns(depth) then @pony_exitcode(180) end

  be return_this_in_turns(depth: USize) =>
    let turns: _ThisInTurns ref = _ThisInTurns
    let same = turns.first(depth)
    if (same isnt turns) or (same.calls != (depth + 1)) then
      @pony_exitcode(121)
    end

  be return_this_often(times: USize) =>
    // Until `extend` returns, only the recursion keeps the chain alive. If a
    // collection frees one, a later chain gets its memory. The depth changes,
    // so that the collections don't all start at the same place.
    var i: USize = 0
    while i < times do
      let chain = _Chain(i.u8()).extend((i % 7) + 1)
      try
        let old = _chains(i % 64)? = chain
        if not old.is_complete(((i - 64) % 7) + 1) then
          @pony_exitcode(114)
        end
      else
        _chains.push(chain)
      end
      i = i + 1
    end

  be return_this_or_another(times: USize) =>
    // As in return_this_often. The last recursive call returns another object,
    // so it can't keep the first one alive for its callers.
    var i: USize = 0
    while i < times do
      let result = _LastReturnsAnother(i.u8()).walk((i % 7) + 1)
      match result
      | let link: _LastReturnsAnother =>
        try
          let old = _links(i % 64)? = link
          if not old.is_complete() then @pony_exitcode(130) end
        else
          _links.push(link)
        end
      else
        @pony_exitcode(131)
      end
      i = i + 1
    end

  be return_pointer(depth: USize) =>
    let expected = Array[U8].init(7, 64)
    let pointer = _PointerHolder.fill(depth)
    // If the pointer doesn't keep its buffer, a buffer that `count` allocates
    // can take the memory.
    _Counter.count(depth, 0)
    if @memcmp(pointer, expected.cpointer(), 64) != 0 then
      @pony_exitcode(115)
    end

class \nodoc\ _Chain
  let _id: U8
  var _length: USize = 0
  var _buffer: Array[U8] = Array[U8]

  new create(id: U8) =>
    _id = id

  fun ref extend(n: USize): _Chain =>
    _buffer = Array[U8].init(_id, 64)
    _length = _length + 1
    if n > 1 then extend(n - 1) end
    this

  fun is_complete(length: USize): Bool =>
    for value in _buffer.values() do
      if value != _id then return false end
    end
    (_length == length) and (_buffer.size() == 64)

class \nodoc\ _LastReturnsAnother
  let _id: U8
  var _buffer: Array[U8] = Array[U8]

  new create(id: U8) =>
    _id = id

  fun ref walk(n: USize): (_LastReturnsAnother | Array[U8]) =>
    _buffer = Array[U8].init(_id, 64)
    if n == 0 then
      return if _id < 255 then return Array[U8].init(0, 64) else this end
    end
    walk(n - 1)
    this

  fun is_complete(): Bool =>
    for value in _buffer.values() do
      if value != _id then return false end
    end
    _buffer.size() == 64

primitive \nodoc\ _Fills
  fun apply(n: USize, array: Array[U8]): Array[U8] =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then apply(n - 1, array) end
    array

class \nodoc\ _Turn
  var number: USize
  var next: USize = 0

  new create(number': USize) =>
    number = number'

class \nodoc\ _TakesTurns
  """
  On x86-64, these methods run in constant stack only if each `_Turn` stays on
  the heap. On other platforms, the optimizer can move it to the stack. The
  arrays stay on the heap everywhere, so there is always something to collect.
  """
  var _buffer: Array[U8] = Array[U8]

  fun ref first(n: USize, last: USize): USize =>
    _buffer = Array[U8].init(0, 64)
    let turn = _Turn(n)
    _advance(turn)
    if n == 0 then last + 1 else second(turn.next, last) end

  fun ref second(n: USize, last: USize): USize =>
    _buffer = Array[U8].init(1, 64)
    let turn = _Turn(n)
    _advance(turn)
    if n == 0 then last + 1 else first(turn.next, last) end

  fun \noinline\ _advance(turn: _Turn) =>
    if turn.number > 0 then turn.next = turn.number - 1 end

class \nodoc\ _NoneInTurns
  var calls: USize = 0
  var _buffer: Array[U8] = Array[U8]

  fun ref first(n: USize) =>
    _buffer = Array[U8].init(0, 64)
    calls = calls + 1
    if n > 0 then second(n - 1) end

  fun ref second(n: USize) =>
    _buffer = Array[U8].init(1, 64)
    calls = calls + 1
    if n == 0 then return end
    first(n - 1)

primitive \nodoc\ _HasName
  fun name(n: USize): String =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then name(n - 1) else "name" end

primitive \nodoc\ _HasNoName
  fun name(n: USize) =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then name(n - 1) end

primitive \nodoc\ _CannotJump
  """
  A recursive call that collects needs a stack frame in these methods. So the
  recursion collects until about a quarter of the stack is used, and then goes
  on with ordinary calls. The optimizer makes loops or jumps of those.
  """
  fun in_loop_else(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then return 42 end
    var i: USize = 0
    while i > n do
      i = i + 1
      0
    else
      in_loop_else(n - 1)
    end

  fun few(n: USize, a: USize, b: USize, c: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then a + b + c else more(n - 1, a, b, c, n, n, n, n, n) end

  fun more(
    n: USize,
    a: USize,
    b: USize,
    c: USize,
    d: USize,
    e: USize,
    f: USize,
    g: USize,
    h: USize)
    : USize
  =>
    Array[U8].init(0, ((d + e + f + g + h) % 8) + 64)
    if n == 0 then a + b + c else few(n - 1, a, b, c) end

  fun counted(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then _plus_one(counted(n - 1)) else 0 end

  fun _plus_one(n: USize): USize => n + 1

  fun counted_in_turns(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n > 0 then _count_the_other(n - 1) + 1 else 0 end

  fun _count_the_other(n: USize): USize =>
    Array[U8].init(1, (n % 8) + 64)
    if n > 0 then counted_in_turns(n - 1) + 1 else 0 end

  fun matched_in_turns(n: USize): Bool =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then return true end
    match \exhaustive\ _match_the_other(n - 1)
    | true => true
    | false => false
    end

  fun _match_the_other(n: USize): Bool =>
    Array[U8].init(1, (n % 8) + 64)
    if n == 0 then return true end
    match \exhaustive\ matched_in_turns(n - 1)
    | true => true
    | false => false
    end

  fun chosen(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then 42 else _first(chosen(n - 1), n) end

  fun _first(a: USize, b: USize): USize => a

  fun converted(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then 42 else converted(n - 1).u8().usize() end

  fun matched_bool(n: USize): Bool =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then return true end
    match \exhaustive\ matched_bool(n - 1)
    | true => true
    | false => false
    end

  fun guarded(n: USize): Bool =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then return true end
    match n
    | let level: USize if guarded(level - 1) => true
    else false
    end

  fun matched(n: USize): USize =>
    Array[U8].init(0, (n % 8) + 64)
    if n == 0 then return 42 end
    match \exhaustive\ matched(n - 1)
    | let result: USize => result
    end

  fun make(n: USize): Array[U8] =>
    let array = Array[U8].init((n % 8).u8(), 1)
    if n > 0 then make(n - 1) end
    array

class \nodoc\ _ThisInTurns
  var calls: USize = 0
  var _buffer: Array[U8] = Array[U8]

  fun ref first(n: USize): _ThisInTurns =>
    _buffer = Array[U8].init(0, 64)
    calls = calls + 1
    if n > 0 then second(n - 1) end
    this

  fun ref second(n: USize): _ThisInTurns =>
    _buffer = Array[U8].init(1, 64)
    calls = calls + 1
    if n > 0 then first(n - 1) end
    this

class \nodoc\ _PointerHolder
  var _buffer: Array[U8] = Array[U8]

  fun ref fill(n: USize): Pointer[U8] tag =>
    _buffer = Array[U8].init(7, 64)
    if n == 0 then _buffer.cpointer() else fill(n - 1) end

class \nodoc\ _Counter
  var calls: USize = 0
  var _buffer: Array[U8] = Array[U8]

  fun ref count(n: USize, total: USize): USize =>
    _buffer = Array[U8].init(0, 64)
    if n == 0 then total else count(n - 1, total + 1) end

  fun ref count_down(n: USize) =>
    if n > 0 then
      _buffer = Array[U8].init(0, 64)
      calls = calls + 1
      count_down(n - 1)
    end

  fun ref count_after_call(n: USize, total: USize): USize =>
    // `held` is in use after this call, so the call passes this method's roots.
    let held = Array[U8].init(1, 8)
    _fill()
    let one = try held(0)?.usize() else 0 end
    if n == 0 then total else count_after_call(n - 1, total + one) end

  fun \noinline\ ref _fill() =>
    var i: U8 = 0
    while i < 2 do
      _buffer = Array[U8].init(i, 64)
      i = i + 1
    end

class \nodoc\ _ReturnsCalls
  """
  Only a `then` clause uses `held`. If a collection frees it, a new array gets
  its memory and fills it with zeros.
  """
  var checked: Bool = false
  var _buffer: Array[U8] = Array[U8]

  fun ref count(n: USize, total: USize): USize =>
    _buffer = Array[U8].init(0, 64)
    if n > 0 then return count(n - 1, total + 1) end
    total

  fun ref count_and_check(n: USize): USize =>
    let held = Array[U8].init(1, 64)
    try
      if n == 0 then error end
      return count(n, 0)
    then
      checked = _is_filled(held)
    end
    0

  fun ref loop_and_check(n: USize): USize =>
    let held = Array[U8].init(1, 64)
    var i: USize = 0
    try
      if n == 0 then error end
      return
        while i < n do
          _buffer = Array[U8].init(0, 64)
          i = i + 1
          i
        else
          0
        end
    then
      checked = _is_filled(held)
    end
    0

  fun _is_filled(array: Array[U8] box): Bool =>
    for value in array.values() do
      if value != 1 then return false end
    end
    array.size() == 64

class \nodoc\ _CountedLink
  let value: USize
  let next: (_CountedLink | None)

  new create(value': USize, next': (_CountedLink | None)) =>
    value = value'
    next = next'

primitive \nodoc\ _BuildCountedList
  fun apply(n: USize, list: (_CountedLink | None)): (_CountedLink | None) =>
    if n == 0 then list else apply(n - 1, _CountedLink(n - 1, list)) end

primitive \nodoc\ _StepAgain
  fun step(n: USize, again: _Step, last: _Step): USize =>
    // The optimizer could move an array of a constant size to the stack.
    let buffer = Array[U8].init(0, (n % 8) + 64)
    if buffer.size() == 0 then return 0 end
    if n == 0 then
      last.step(n, again, last)
    else
      again.step(n - 1, again, last)
    end

primitive \nodoc\ _Opaque
  """
  Returns `n`, but the optimizer can't tell that. It can remove a parameter that
  always has the same constant.
  """
  fun \noinline\ apply(n: USize): USize => DoNotOptimise[USize](n); n

primitive \nodoc\ _OmitsAgain
  fun few(
    n: USize,
    again: _Omits,
    last: _Omits,
    a: USize = _Opaque(2))
    : USize
  =>
    let buffer = Array[U8].init(0, (n % 8) + 62 + a)
    if buffer.size() == 0 then return 0 end
    if n == 0 then
      last.few(n, again, last)
    else
      again.few(n - 1, again, last)
    end

  fun many(
    n: USize,
    again: _Omits,
    last: _Omits,
    a: USize = _Opaque(2),
    b: USize = _Opaque(3),
    c: USize = _Opaque(4),
    d: USize = _Opaque(5))
    : USize
  =>
    let buffer = Array[U8].init(0, (n % 8) + 50 + a + b + c + d)
    if buffer.size() == 0 then return 0 end
    if n == 0 then
      last.many(n, again, last)
    else
      again.many(n - 1, again, last)
    end

primitive \nodoc\ _OmitsLast
  fun few(n: USize, again: _Omits, last: _Omits, a: USize = 42): USize => a

  fun many(
    n: USize,
    again: _Omits,
    last: _Omits,
    a: USize = 30,
    b: USize = 7,
    c: USize = 4,
    d: USize = 1)
    : USize
  =>
    a + b + c + d

primitive \nodoc\ _Inherits is _Recurses
  fun last(a: USize = 42): USize => a

primitive \nodoc\ _StepLast
  fun step(n: USize, again: _Step, last: _Step): USize => 42

// `again` and `next_level` have at most two parameters in each type below,
// because with the receiver and the caller's GC frame that is all that x86-64
// Windows and 32-bit ARM pass in registers.
interface \nodoc\ val _FewerAgain
  fun again(n: USize): USize

primitive \nodoc\ _FewerSteps
  fun apply(): _FewerAgain =>
    if _Opaque(1) == 1 then _FewerStep else _FewerLast end

primitive \nodoc\ _FewerStep
  fun again(n: USize, a: USize = _Opaque(2)): USize =>
    let buffer = Array[U8].init(0, (n % 8) + 62 + a)
    if buffer.size() == 0 then return 0 end
    if n == 0 then 40 + a else _FewerSteps().again(n - 1) end

primitive \nodoc\ _FewerLast
  fun again(n: USize): USize => n

interface \nodoc\ val _DefaultAgain
  fun next_level(n: USize): USize

primitive \nodoc\ _CollectingDefaults
  fun apply(): _DefaultAgain =>
    if _Opaque(1) == 1 then _CollectingDefault else _NoDefault end

class \nodoc\ val _CollectingDefault
  let _own: _Filled = _Filled(3)

  new val create() => None

  fun next_level(n: USize, a: _Filled = _MakesFilled(2)): USize =>
    if (a.sum() != 2) or (_own.sum() != 3) then return 0 end
    if n == 0 then 42 else _CollectingDefaults().next_level(n - 1) end

primitive \nodoc\ _NoDefault
  fun next_level(n: USize): USize => n

primitive \nodoc\ _MakesFilled
  fun apply(times: USize): _Filled =>
    _Filled(_Churn(times) + 2)
