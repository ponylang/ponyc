actor \nodoc\ _DeepRecursion
  """
  Recurses deeper than the stack allows if each level keeps a stack frame. The
  recursive call is the last thing that each method does.

  Each call from a behavior is a statement of its own: the actor can't collect
  during a call in the condition of an `if`.
  """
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

primitive \nodoc\ _StepLast
  fun step(n: USize, again: _Step, last: _Step): USize => 42
