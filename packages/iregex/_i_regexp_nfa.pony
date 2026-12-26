// NFA state kind primitives
primitive _NFASplit
  """
  Epsilon branch: follow both out1 and out2.
  """

primitive _NFACharRange
  """
  Match codepoint in sorted ranges, then follow out1.
  """

primitive _NFADot
  """
  Match any codepoint except newline (U+000A) and carriage return (U+000D),
  then follow out1. Per XSD regex semantics (RFC 9485).
  """

primitive _NFAMatch
  """
  Accepting state.
  """

type _NFAStateKind is (_NFASplit | _NFACharRange | _NFADot | _NFAMatch)

class val _NFA
  """
  Compiled Thompson NFA. Parallel arrays indexed by state number.
  Immutable after construction.
  """
  let kinds: Array[_NFAStateKind] val
  let out1: Array[USize] val
  let out2: Array[USize] val
  let ranges: Array[Array[(U32, U32)] val] val
  let negated: Array[Bool] val
  let num_states: USize
  let start_state: USize

  new val _create(
    kinds': Array[_NFAStateKind] val,
    out1': Array[USize] val,
    out2': Array[USize] val,
    ranges': Array[Array[(U32, U32)] val] val,
    negated': Array[Bool] val,
    start': USize)
  =>
    kinds = kinds'
    out1 = out1'
    out2 = out2'
    ranges = ranges'
    negated = negated'
    num_states = kinds'.size()
    start_state = start'

class _NFAFragment
  """
  Intermediate result during NFA construction. Tracks a start state and
  dangling outputs that need to be patched to the next state.
  Each output is (state_index, is_out2).
  """
  let start: USize
  let outs: Array[(USize, Bool)] ref

  new create(start': USize, outs': Array[(USize, Bool)] ref) =>
    start = start'
    outs = outs'

// The steps that make one fragment out of the last one or two.
primitive _JoinAlternation
primitive _JoinConcatenation
primitive _JoinStar
primitive _JoinPlus
primitive _JoinOptional

type _JoinStep is
  ( _JoinAlternation
  | _JoinConcatenation
  | _JoinStar
  | _JoinPlus
  | _JoinOptional )

class val _Copies
  """
  Copies of `expr` in a row: `required` of them, and then `optional` ones. With
  `last_repeats`, the last required one can repeat.
  """
  let expr: _RegexNode
  let required: USize
  let optional: USize
  let last_repeats: Bool
  let first: Bool

  new val create(
    expr': _RegexNode,
    required': USize,
    optional': USize,
    last_repeats': Bool,
    first': Bool = true)
  =>
    expr = expr'
    required = required'
    optional = optional'
    last_repeats = last_repeats'
    first = first'

  fun next(): (_Copies | None) =>
    """
    The copies after the first one.
    """
    if required > 1 then
      _Copies(expr, required - 1, optional, last_repeats, false)
    elseif (required == 1) and (optional > 0) then
      _Copies(expr, 0, optional, last_repeats, false)
    elseif (required == 0) and (optional > 1) then
      _Copies(expr, 0, optional - 1, last_repeats, false)
    end

class _NFABuildCtx
  """
  Mutable NFA construction context. Builds parallel arrays of state data.

  build_node() is partial: it raises when the NFA exceeds _max_states (10,000).
  The caller (_NFABuilder.build) propagates the error to IRegexpCompiler, which
  converts it to an IRegexpParseError.

  A pattern can be as long as its author likes, so build_node() isn't recursive.
  """
  var _kinds: Array[_NFAStateKind] ref = Array[_NFAStateKind]
  var _out1: Array[USize] ref = Array[USize]
  var _out2: Array[USize] ref = Array[USize]
  var _ranges: Array[Array[(U32, U32)] val] ref = Array[Array[(U32, U32)] val]
  var _negated: Array[Bool] ref = Array[Bool]
  let _max_states: USize = 10_000
  let _none: USize = USize.max_value()

  fun ref _add_split(o1: USize, o2: USize): USize =>
    let idx = _kinds.size()
    _kinds.push(_NFASplit)
    _out1.push(o1)
    _out2.push(o2)
    _ranges.push(recover val Array[(U32, U32)] end)
    _negated.push(false)
    idx

  fun ref _add_char(r: Array[(U32, U32)] val, neg: Bool): USize =>
    let idx = _kinds.size()
    _kinds.push(_NFACharRange)
    _out1.push(_none)
    _out2.push(_none)
    _ranges.push(r)
    _negated.push(neg)
    idx

  fun ref _add_dot(): USize =>
    let idx = _kinds.size()
    _kinds.push(_NFADot)
    _out1.push(_none)
    _out2.push(_none)
    _ranges.push(recover val Array[(U32, U32)] end)
    _negated.push(false)
    idx

  fun ref _add_match(): USize =>
    let idx = _kinds.size()
    _kinds.push(_NFAMatch)
    _out1.push(_none)
    _out2.push(_none)
    _ranges.push(recover val Array[(U32, U32)] end)
    _negated.push(false)
    idx

  fun ref patch(outs: Array[(USize, Bool)] ref, target: USize) =>
    """
    Set all dangling outputs to point to target state.

    The array accesses here are guaranteed valid: every (idx, is_out2) pair
    in outs was created by _add_split/_add_char/_add_dot which pushed to both
    _out1 and _out2. An out-of-bounds index would indicate a bug in the NFA
    builder, not a runtime condition.
    """
    for (idx, is_out2) in outs.values() do
      try
        if is_out2 then
          _out2(idx)? = target
        else
          _out1(idx)? = target
        end
      else
        _Unreachable()
      end
    end

  fun state_count(): USize =>
    _kinds.size()

  fun ref build_node(root: _RegexNode): _NFAFragment ? =>
    """
    Compile an AST node to an NFA fragment via Thompson construction.
    """
    // `todo` is what's left to do, with the next step last. A node with other
    // nodes in it puts them there, and before them the step that joins their
    // fragments. `done` has the fragments that wait for that.
    let todo: Array[(_RegexNode | _Copies | _JoinStep)] = [root]
    let done = Array[_NFAFragment]

    while todo.size() > 0 do
      if _kinds.size() > _max_states then error end

      match \exhaustive\ try todo.pop()? else _Unreachable(); error end
      | let lit: _Literal =>
        let ranges' = recover val [(lit.codepoint, lit.codepoint)] end
        let s = _add_char(ranges', false)
        done.push(_NFAFragment(s, [(s, false)]))
      | _Dot =>
        let s = _add_dot()
        done.push(_NFAFragment(s, [(s, false)]))
      | let cc: _CharClass =>
        let s = _add_char(cc.ranges, cc.negated)
        done.push(_NFAFragment(s, [(s, false)]))
      | _EmptyMatch => done.push(_empty())
      | let alt: _Alternation =>
        todo .> push(_JoinAlternation) .> push(alt.right) .> push(alt.left)
      | let cat: _Concatenation =>
        todo .> push(_JoinConcatenation) .> push(cat.right) .> push(cat.left)
      | let q: _Quantified => _add_quantified(q, todo, done)
      | let c: _Copies => _add_copy(c, todo)
      | let step: _JoinStep => _join(step, done)?
      end
    end

    done.pop()?

  fun ref _empty(): _NFAFragment =>
    // Split state with both outputs dangling — patches to same target
    let s = _add_split(_none, _none)
    _NFAFragment(s, [(s, false); (s, true)])

  fun ref _add_quantified(
    q: _Quantified,
    todo: Array[(_RegexNode | _Copies | _JoinStep)],
    done: Array[_NFAFragment])
  =>
    match \exhaustive\ q.max_count
    | None =>
      if q.min_count == 0 then
        todo .> push(_JoinStar) .> push(q.expr)
      else
        // {n,}: n copies, and the last one can repeat
        todo.push(_Copies(q.expr, q.min_count, 0, true))
      end
    | let max_count: USize =>
      if max_count == 0 then
        done.push(_empty())
      else
        // {n,m}: n copies, and then m - n that are optional
        todo.push(
          _Copies(q.expr, q.min_count, max_count - q.min_count, false))
      end
    end

  fun ref _add_copy(
    c: _Copies,
    todo: Array[(_RegexNode | _Copies | _JoinStep)])
  =>
    match c.next()
    | let rest: _Copies => todo.push(rest)
    end
    if not c.first then todo.push(_JoinConcatenation) end
    if c.required == 0 then
      todo.push(_JoinOptional)
    elseif c.last_repeats and (c.required == 1) then
      todo.push(_JoinPlus)
    end
    todo.push(c.expr)

  fun ref _join(step: _JoinStep, done: Array[_NFAFragment]) ? =>
    let last = done.pop()?
    done.push(
      match \exhaustive\ step
      | _JoinAlternation =>
        let left = done.pop()?
        let s = _add_split(left.start, last.start)
        _NFAFragment(s, _merge_outs(left.outs, last.outs))
      | _JoinConcatenation =>
        let left = done.pop()?
        patch(left.outs, last.start)
        _NFAFragment(left.start, last.outs)
      | _JoinStar =>
        let s = _add_split(last.start, _none)
        patch(last.outs, s) // loop back
        _NFAFragment(s, [(s, true)])
      | _JoinPlus =>
        let s = _add_split(last.start, _none)
        patch(last.outs, s) // loop back
        _NFAFragment(last.start, [(s, true)])
      | _JoinOptional =>
        let s = _add_split(last.start, _none)
        _NFAFragment(s, _merge_outs(last.outs, [(s, true)]))
      end)

  fun _merge_outs(
    a: Array[(USize, Bool)] ref,
    b: Array[(USize, Bool)] ref)
    : Array[(USize, Bool)] ref
  =>
    """
    All the outputs of `a` and `b`, in any order. This changes and returns one
    of the two. It adds the smaller one to the larger one, so that many nodes in
    each other don't copy the same outputs again and again.
    """
    (let large, let small) = if a.size() < b.size() then (b, a) else (a, b) end
    large.append(small)
    large

  fun ref to_nfa(start: USize): _NFA =>
    """
    Freeze mutable ref arrays to val by copying into iso arrays.
    """
    let sz = _kinds.size()
    let k = recover iso Array[_NFAStateKind](sz) end
    let o1 = recover iso Array[USize](sz) end
    let o2 = recover iso Array[USize](sz) end
    let r = recover iso Array[Array[(U32, U32)] val](sz) end
    let n = recover iso Array[Bool](sz) end
    var i: USize = 0
    while i < sz do
      try
        k.push(_kinds(i)?)
        o1.push(_out1(i)?)
        o2.push(_out2(i)?)
        r.push(_ranges(i)?)
        n.push(_negated(i)?)
      else
        _Unreachable()
      end
      i = i + 1
    end
    _NFA._create(
      consume k,
      consume o1,
      consume o2,
      consume r,
      consume n,
      start)

primitive _NFABuilder
  """
  Build an NFA from a _RegexNode AST.
  """

  fun build(ast: _RegexNode): _NFA ? =>
    let ctx: _NFABuildCtx ref = _NFABuildCtx
    let frag = ctx.build_node(ast)?
    let match_state = ctx._add_match()
    ctx.patch(frag.outs, match_state)
    ctx.to_nfa(frag.start)
