// pony-lint: off style/file-naming
// pony-lint: on style/file-naming
use @pony_get_exitcode[I32]()

actor \nodoc\ _CalledByCodegen
  """
  In each behavior except `many_classes`, one piece of code makes nearly all the
  garbage, far past the collection threshold. It is a default argument that the
  called method's class has, the method that a dispatch calls,
  the `eq` of a value pattern, or the expression of the pattern. The heap has to
  be swept while that code runs, except in `untraceable_argument`, where the
  collector can't trace an argument. What the calls still need has to survive.
  """
  let _times: USize

  new create(times: USize) =>
    _times = times
    default_argument()
    later_default()
    parameter_types()
    fewer_parameters()
    many_classes()
    many_classes_default()
    many_classes_method()
    many_classes_fewer_parameters()
    tag_receiver()
    wide_recursion()
    pattern()
    pattern_operand()
    pattern_default()
    pattern_expression()
    tuple_pattern()
    pattern_fewer_parameters()
    boxed_tuple_pattern()
    boxed_tuple_expression()
    whole_tuple()
    union_operand()
    union_operand_default()
    union_pattern()
    recursive_default()
    recursive_default_and_method()
    recursive_eq()
    untraceable_argument()
    inherited_default()
    constructor_default()
    partial_method()
    iso_receiver()
    weaker_parameter()
    sent_default()
    function_for_a_behavior()

  fun _defaults(): _Defaults =>
    if _times > 0 then _DefaultsFirst else _DefaultsSecond end

  be default_argument() =>
    // Only the default argument makes much garbage.
    let c = _defaults()
    if c.only(_Filled(1)) != 2 then @pony_exitcode(182) end

  be later_default() =>
    // The second default argument runs after the first one made its array.
    let c = _defaults()
    if c.both(_Filled(1)) != 6 then @pony_exitcode(183) end

  be parameter_types() =>
    // Only the arguments of the call refer to these objects.
    let c = _defaults()
    let sum =
      c.mixed(recover _Filled(1) end, (_Filled(2), _Filled(3)), _Filled(4))
    if sum != 10 then @pony_exitcode(184) end

  be fewer_parameters() =>
    let c: _Fewer = if _times > 0 then _FewerFirst else _FewerSecond end
    if c.fewer(_Filled(1)) != 3 then @pony_exitcode(185) end

  be many_classes() =>
    // The other classes of `_Many`. None of them makes much garbage.
    _one_of_many(_ManySecond, 3)
    _one_of_many(_ManyThird, 4)
    _one_of_many(_ManyFifth, 6)

  be many_classes_default() =>
    // This call isn't in a loop, because in a loop that polls, a call on this
    // many classes doesn't collect.
    _one_of_many(_ManyFirst, 2)

  be many_classes_method() => _one_of_many(_ManyFourth, 5)

  be many_classes_fewer_parameters() =>
    let c: _ManyFewer =
      match _times
      | 0 => _ManyFewerSecond
      | 1 => _ManyFewerThird
      | 2 => _ManyFewerFourth
      | 3 => _ManyFewerFifth
      else
        _ManyFewerFirst
      end
    if c.many_fewer(_Filled(1)) != 7 then @pony_exitcode(227) end

  be tag_receiver() =>
    let c: _TagReceiver tag =
      if _times > 0 then _TagReceiverFirst else _TagReceiverSecond end
    if c.tagged(_Filled(1)) != 5 then @pony_exitcode(228) end

  be wide_recursion() =>
    // The method that runs has more parameters than any platform passes in
    // registers. The interface's method has two.
    let c: _Wide = if _times > 0 then _WideFirst else _WideSecond end
    if c.wide(10, _Filled(1)) != 231 then @pony_exitcode(229) end

  fun \noinline\ _one_of_many(c: _Many, want: USize) =>
    if c.many(_Filled(1)) != want then @pony_exitcode(186) end

  be pattern() =>
    match _Filled(1)
    | _Equals(2, _times) => @pony_exitcode(187)
    | _Equals(1, _times) => None
    else
      @pony_exitcode(188)
    end

  be pattern_operand() =>
    // `eq` takes a `tag`, and the next case reads the operand's fields.
    let filled: (_Filled | None) = if _times > 0 then _Filled(5) end
    match consume filled
    | _EqualsTag(_times) => @pony_exitcode(189)
    | let f: _Filled => if f.sum() != 5 then @pony_exitcode(190) end
    else
      @pony_exitcode(191)
    end

  be pattern_default() =>
    match _Filled(1)
    | _EqualsWithDefault(1) => None
    else
      @pony_exitcode(192)
    end

  be pattern_expression() =>
    match _Filled(3)
    | _Equals(_Churn(_times) + 3, 0) => None
    else
      @pony_exitcode(193)
    end

  be tuple_pattern() =>
    // The rest of the tuple is still in use when the first element is compared.
    match (_Filled(1), _Filled(2))
    | (_Equals(1, _times), let f: _Filled) =>
      if f.sum() != 2 then @pony_exitcode(194) end
    else
      @pony_exitcode(195)
    end

  be pattern_fewer_parameters() =>
    let w: _FewerEq = if _times > 0 then _WrapsFirst else _WrapsSecond end
    match _Wrapped(1)
    | w => None
    else
      @pony_exitcode(197)
    end

  be boxed_tuple_pattern() =>
    // While the first element is compared, the code still has the address of
    // the second one, and the actor doesn't collect. So it's the second element
    // that is compared with an `eq` that makes garbage.
    match _boxed_tuple()
    | (_Equals(1, 0), _EqualsWithDefault(3)) => @pony_exitcode(200)
    | (let f: _Filled, _EqualsWithDefault(2)) =>
      if f.sum() != 1 then @pony_exitcode(201) end
    else
      @pony_exitcode(202)
    end

  be boxed_tuple_expression() =>
    match _boxed_tuple()
    | (let f: _Filled, _Equals(_Churn(_times) + 2, 0)) =>
      if f.sum() != 1 then @pony_exitcode(196) end
    else
      @pony_exitcode(212)
    end

  be whole_tuple() =>
    // `eq` takes the tuple that the box has. The next case reads it again.
    match _boxed_tuple()
    | _EqualsPair => @pony_exitcode(213)
    | (let f: _Filled, let g: _Filled) =>
      if (f.sum() + g.sum()) != 3 then @pony_exitcode(218) end
    else
      @pony_exitcode(219)
    end

  fun _boxed_tuple(): ((_Filled, _Filled) | None) =>
    if _times > 0 then (_Filled(1), _Filled(2)) end

  be union_operand() =>
    // The type of the operand isn't a subtype of what `eq` takes, which is a
    // `tag`. The next case reads the operand's fields.
    match _filled_or_string()
    | _EqualsTag(_times) => @pony_exitcode(220)
    | let f: _Filled => if f.sum() != 5 then @pony_exitcode(221) end
    else
      @pony_exitcode(222)
    end

  be union_operand_default() =>
    match _filled_or_string()
    | _EqualsTagWithDefault => @pony_exitcode(224)
    | let f: _Filled => if f.sum() != 5 then @pony_exitcode(225) end
    else
      @pony_exitcode(226)
    end

  fun _filled_or_string(): (_Filled | String) =>
    if _times > 0 then _Filled(5) else "" end

  be union_pattern() =>
    let e: (_Equals | _EqualsWithDefault) =
      if _times > 0 then _EqualsWithDefault(1) else _Equals(1, 0) end
    match _Filled(1)
    | e => None
    else
      @pony_exitcode(223)
    end

  be recursive_default() =>
    // Each level's default argument makes the next call. Each level has an
    // argument and a local that it reads after that.
    let sum = _with_depth(1_000, {() => _RecursiveDefaults().via(_Filled(1)) })
    if sum != 1_001 then @pony_exitcode(214) end

  be recursive_default_and_method() =>
    let sum =
      _with_depth(1_000, {() => _RecursiveDefaults().both(500, _Filled(1)) })
    if sum != 1_501 then @pony_exitcode(215) end

  fun _with_depth(depth: I32, f: {(): USize}): USize =>
    """
    Calls `f` with `depth` in the exit code, where `_NextLevel` counts the
    levels down. A default argument can't read a parameter or a field, and the
    actor can still collect after it calls `pony_get_exitcode`.
    """
    let exitcode = @pony_get_exitcode()
    @pony_exitcode(depth)
    let result = f()
    @pony_exitcode(exitcode)
    result

  be recursive_eq() =>
    match _Filled(1)
    | _EqualsLevel(1_000) => None
    else
      @pony_exitcode(216)
    end

  be untraceable_argument() =>
    // The collector can't trace the struct, so the actor doesn't collect while
    // the default argument runs.
    let c: _TakesStruct =
      if _times > 0 then _TakesStructFirst else _TakesStructSecond end
    if c.take(_Filled(1), _NotTraced) != 2 then @pony_exitcode(217) end

  be inherited_default() =>
    // In the class's copy of `inherited`, the receiver of `only` has a known
    // class.
    if _DefaultsFirst.create().inherited(_Filled(1)) != 3 then
      @pony_exitcode(203)
    end

  be constructor_default() =>
    if _Makes[_MadeWithDefault]() != 4 then @pony_exitcode(204) end

  be partial_method() =>
    let c: _Partial = if _times > 0 then _PartialFirst else _PartialSecond end
    try
      if c.may_fail(_Filled(1))? != 1 then @pony_exitcode(205) end
    else
      @pony_exitcode(206)
    end
    try
      c.may_fail(_Filled(2))?
      @pony_exitcode(207)
    end

  be iso_receiver() =>
    let c: _IsoReceiver iso =
      if _times > 0 then
        recover _IsoReceiverFirst end
      else
        recover _IsoReceiverSecond end
      end
    if (consume c).give(_Filled(1)) != 8 then @pony_exitcode(208) end

  be weaker_parameter() =>
    // The method that runs takes a `tag`. The behavior still reads the object.
    let filled = _Filled(3)
    let c: _Weaker = if _times > 0 then _WeakerFirst else _WeakerSecond end
    if c.weaker(filled) != 0 then @pony_exitcode(209) end
    if filled.sum() != 3 then @pony_exitcode(210) end

  be sent_default() =>
    let to: _Receives =
      if _times > 0 then _ReceivesFirst else _ReceivesSecond end
    to.receive(recover _Filled(1) end)

  be function_for_a_behavior() =>
    // The receiver is a class, so the caller runs the function itself.
    let held = _Filled(2)
    let to: _Answers = if _times > 0 then _AnswersNow else _AnswersLater end
    to
      .> answer(recover _Filled(3) end)
      .> answer(recover _Filled(3) end)
    if held.sum() != 2 then @pony_exitcode(230) end

primitive \nodoc\ _Churn
  fun apply(times: USize): USize =>
    """
    Makes garbage and returns 0. If a collection frees an object that is still
    in use, one of these objects can get its memory.
    """
    var i: USize = 0
    while i < times do
      let garbage = _Filled((i % 8) + 100)
      if garbage.sum() < 100 then return 1 end
      i = i + 1
    end
    0

class \nodoc\ _Filled
  let _array: Array[USize]

  new create(value: USize) =>
    _array = Array[USize].init(value, 8 + (value % 2))

  fun box sum(): USize =>
    """
    The value, or 1000 if the array doesn't have it everywhere.
    """
    let first = try _array(0)? else return 1000 end
    for value in _array.values() do
      if value != first then return 1000 end
    end
    if _array.size() == (8 + (first % 2)) then first else 1000 end

trait \nodoc\ _Defaults
  fun only(a: _Filled, b: USize = 0): USize
  fun inherited(a: _Filled): USize => only(a) + a.sum()
  fun both(a: _Filled, b: _Filled = _Filled(0), c: USize = 0): USize

  fun mixed(a: _Filled iso, b: (_Filled, _Filled), c: _Filled, d: USize = 0)
    : USize

class \nodoc\ _DefaultsFirst is _Defaults
  let _own: _Filled = _Filled(0)

  new create() => None

  // A default argument can't read a field or a parameter, so the number of
  // objects is a literal.
  fun only(a: _Filled, b: USize = _Churn(100_000) + 1): USize =>
    a.sum() + b + _own.sum()

  fun both(a: _Filled, b: _Filled = _Filled(5), c: USize = _Churn(100_000))
    : USize
  =>
    a.sum() + b.sum() + c + _own.sum()

  fun mixed(
    a: _Filled iso,
    b: (_Filled, _Filled),
    c: _Filled,
    d: USize = _Churn(100_000))
    : USize
  =>
    let a': _Filled = consume a
    a'.sum() + b._1.sum() + b._2.sum() + c.sum() + d + _own.sum()

class \nodoc\ _DefaultsSecond is _Defaults
  new create() => None
  fun only(a: _Filled, b: USize = 1): USize => a.sum() + b

  fun both(a: _Filled, b: _Filled = _Filled(5), c: USize = 0): USize =>
    a.sum() + b.sum() + c

  fun mixed(a: _Filled iso, b: (_Filled, _Filled), c: _Filled, d: USize = 0)
    : USize
  =>
    d

trait \nodoc\ _Many
  fun many(a: _Filled, b: USize = 0): USize

class \nodoc\ _ManyFirst is _Many
  new create() => None
  fun many(a: _Filled, b: USize = _Churn(100_000) + 1): USize => a.sum() + b

class \nodoc\ _ManySecond is _Many
  new create() => None
  fun many(a: _Filled, b: USize = 2): USize => a.sum() + b

class \nodoc\ _ManyThird is _Many
  new create() => None
  fun many(a: _Filled, b: USize = 3): USize => a.sum() + b

class \nodoc\ _ManyFourth is _Many
  // Only the method itself collects.
  new create() => None
  fun many(a: _Filled, b: USize = 4): USize => _Churn(100_000) + a.sum() + b

class \nodoc\ _ManyFifth is _Many
  new create() => None
  fun many(a: _Filled, b: USize = 5): USize => a.sum() + b

interface \nodoc\ _ManyFewer
  fun many_fewer(a: _Filled): USize

class \nodoc\ _ManyFewerFirst
  new create() => None

  fun many_fewer(
    a: _Filled,
    b: _Filled = _Filled(6),
    c: USize = _Churn(100_000))
    : USize
  =>
    a.sum() + b.sum() + c

class \nodoc\ _ManyFewerSecond
  new create() => None
  fun many_fewer(a: _Filled): USize => 2

class \nodoc\ _ManyFewerThird
  new create() => None
  fun many_fewer(a: _Filled): USize => 3

class \nodoc\ _ManyFewerFourth
  new create() => None
  fun many_fewer(a: _Filled): USize => 4

class \nodoc\ _ManyFewerFifth
  new create() => None
  fun many_fewer(a: _Filled): USize => 5

interface \nodoc\ _TagReceiver
  fun tag tagged(a: _Filled, b: USize = 0): USize

class \nodoc\ _TagReceiverFirst
  new create() => None

  fun tag tagged(a: _Filled, b: USize = _Churn(100_000) + 4): USize =>
    a.sum() + b

class \nodoc\ _TagReceiverSecond
  new create() => None
  fun tag tagged(a: _Filled, b: USize = 0): USize => b

interface \nodoc\ _Wide
  fun wide(n: USize, a: _Filled): USize

class \nodoc\ _WideFirst
  new create() => None

  fun wide(
    n: USize,
    a: _Filled,
    b: USize = 2,
    c: USize = 3,
    d: USize = 4,
    e: USize = 5,
    f: USize = 6,
    g: USize = 0,
    h: USize = _Churn(100_000))
    : USize
  =>
    let sum = a.sum() + b + c + d + e + f + g + h
    if n == 0 then return sum end
    let next: _Wide = if sum > 0 then _WideFirst else _WideSecond end
    sum + next.wide(n - 1, a)

class \nodoc\ _WideSecond
  new create() => None
  fun wide(n: USize, a: _Filled): USize => 0

interface \nodoc\ _Fewer
  fun fewer(a: _Filled): USize

class \nodoc\ _FewerFirst
  new create() => None

  fun fewer(a: _Filled, b: _Filled = _Filled(2), c: USize = _Churn(100_000))
    : USize
  =>
    a.sum() + b.sum() + c

class \nodoc\ _FewerSecond
  new create() => None
  fun fewer(a: _Filled): USize => a.sum()

class \nodoc\ _Equals
  let _value: USize
  let _times: USize

  new create(value: USize, times: USize) =>
    _value = value
    _times = times

  fun eq(that: _Filled): Bool =>
    (that.sum() + _Churn(_times)) == _value

class \nodoc\ _EqualsTag
  let _times: USize

  new create(times: USize) => _times = times

  fun eq(that: (_Filled tag | None)): Bool => _Churn(_times) == 1

class \nodoc\ _EqualsWithDefault
  let _value: USize

  new create(value: USize) => _value = value

  fun eq(that: _Filled, more: USize = _Churn(100_000)): Bool =>
    (that.sum() + more) == _value

class \nodoc\ _EqualsPair
  new create() => None

  fun eq(that: (_Filled, _Filled), more: USize = _Churn(100_000)): Bool =>
    (that._1.sum() + that._2.sum() + more) == 1

class \nodoc\ _Wrapped
  let filled: _Filled

  new create(value: USize) => filled = _Filled(value)

interface \nodoc\ _FewerEq
  fun eq(that: _Wrapped): Bool

class \nodoc\ _WrapsFirst
  new create() => None

  fun eq(that: _Wrapped, more: USize = _Churn(100_000)): Bool =>
    (that.filled.sum() + more) == 1

class \nodoc\ _WrapsSecond
  new create() => None
  fun eq(that: _Wrapped): Bool => that.filled.sum() == 1

interface \nodoc\ _MakesOne
  new create(a: _Filled, b: USize = 0)
  fun sum(): USize

class \nodoc\ _MadeWithDefault
  let _sum: USize

  new create(a: _Filled, b: USize = _Churn(100_000) + 1) => _sum = a.sum() + b
  fun sum(): USize => _sum

primitive \nodoc\ _Makes[A: _MakesOne #read]
  fun apply(): USize => A(_Filled(3)).sum()

interface \nodoc\ _Partial
  fun may_fail(a: _Filled, b: USize = 0): USize ?

class \nodoc\ _PartialFirst
  new create() => None

  fun may_fail(a: _Filled, b: USize = _Churn(100_000)): USize ? =>
    if a.sum() == 1 then 1 + b else error end

class \nodoc\ _PartialSecond
  new create() => None
  fun may_fail(a: _Filled, b: USize = 0): USize ? => error

interface \nodoc\ _IsoReceiver
  fun iso give(a: _Filled, b: USize = 0): USize

class \nodoc\ _IsoReceiverFirst
  let _own: _Filled = _Filled(7)

  fun iso give(a: _Filled, b: USize = _Churn(100_000)): USize =>
    a.sum() + b + _own.sum()

class \nodoc\ _IsoReceiverSecond
  fun iso give(a: _Filled, b: USize = 0): USize => b

interface \nodoc\ _Weaker
  fun weaker(a: _Filled, b: USize = 0): USize

class \nodoc\ _WeakerFirst
  new create() => None
  fun weaker(a: _Filled tag, b: USize = _Churn(100_000)): USize => b

class \nodoc\ _WeakerSecond
  new create() => None
  fun weaker(a: _Filled, b: USize = 0): USize => a.sum() + b

interface \nodoc\ tag _Receives
  be receive(a: _Filled iso, b: USize = 0)

actor \nodoc\ _ReceivesFirst
  new create() => None

  be receive(a: _Filled iso, b: USize = _Churn(100_000)) =>
    if ((consume ref a).sum() + b) != 1 then @pony_exitcode(211) end

actor \nodoc\ _ReceivesSecond
  new create() => None
  be receive(a: _Filled iso, b: USize = 0) => None

class \nodoc\ _EqualsTagWithDefault
  new create() => None

  fun eq(that: _Filled tag, more: USize = _Churn(100_000)): Bool => more == 1

trait \nodoc\ tag _Answers
  be answer(a: _Filled iso)

class \nodoc\ _AnswersNow is _Answers
  new create() => None

  fun tag answer(a: _Filled iso) =>
    if ((consume ref a).sum() + _Churn(100_000)) != 3 then
      @pony_exitcode(231)
    end

actor \nodoc\ _AnswersLater is _Answers
  new create() => None
  be answer(a: _Filled iso) => None

class \nodoc\ _EqualsLevel
  let _level: USize

  new create(level: USize) => _level = level

  fun eq(that: _Filled): Bool =>
    if _Churn(300) != 0 then return false end
    if _level == 0 then return that.sum() == 1 end
    let held = _Filled(_level % 8)
    let equal =
      match that
      | _EqualsLevel(_level - 1) => that.sum() == 1
      else false end
    equal and (held.sum() == (_level % 8))

trait \nodoc\ _RecursiveDefault
  fun via(a: _Filled, b: USize = 0): USize
  fun both(n: USize, a: _Filled, b: USize = 0): USize

primitive \nodoc\ _RecursiveDefaults
  fun \noinline\ apply(): _RecursiveDefault =>
    if _Opaque(1) == 1 then _RecursiveDefaultFirst
    else _RecursiveDefaultSecond end

class \nodoc\ _RecursiveDefaultFirst is _RecursiveDefault
  new create() => None
  fun via(a: _Filled, b: USize = _NextLevel(false)): USize => a.sum() + b

  fun both(n: USize, a: _Filled, b: USize = _NextLevel(true)): USize =>
    if n == 0 then
      a.sum() + b
    else
      let rest = _RecursiveDefaults().both(n - 1, _Filled(1))
      a.sum() + b + rest
    end

class \nodoc\ _RecursiveDefaultSecond is _RecursiveDefault
  new create() => None
  fun via(a: _Filled, b: USize = 0): USize => b
  fun both(n: USize, a: _Filled, b: USize = 0): USize => b

primitive \nodoc\ _NextLevel
  fun apply(both: Bool): USize =>
    if _Churn(100) != 0 then return 10_000 end
    let left = @pony_get_exitcode().usize()
    if left == 0 then return 0 end
    @pony_exitcode((left - 1).i32())
    let held = _Filled(left % 8)
    let rest =
      if both then _RecursiveDefaults().both(0, _Filled(1))
      else _RecursiveDefaults().via(_Filled(1)) end
    if held.sum() == (left % 8) then rest else 10_000 end

interface \nodoc\ _TakesStruct
  fun take(a: _Filled, s: _NotTraced, b: USize = 0): USize

class \nodoc\ _TakesStructFirst
  new create() => None

  fun take(a: _Filled, s: _NotTraced, b: USize = _Churn(100_000)): USize =>
    a.sum() + b + s.value.usize()

class \nodoc\ _TakesStructSecond
  new create() => None
  fun take(a: _Filled, s: _NotTraced, b: USize = 0): USize => b
