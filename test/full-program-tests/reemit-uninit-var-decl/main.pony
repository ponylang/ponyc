use @pony_exitcode[None](code: I32)

class _Holder
  var v: U32 = 0

class val _Tag
  let n: U32

  new val create(n': U32) =>
    n = n'

  fun eq(that: box->_Tag): Bool =>
    n == that.n

actor Main
  let _env: Env
  var _ok: Bool = true

  new create(env: Env) =>
    _env = env
    _test_while()
    _test_while_and()
    _test_union_tuple_destructure()
    _test_dynamic_match_numeric()
    _test_dynamic_match_constructor()
    if _ok then
      @pony_exitcode(1)
    end

  fun ref _check(cond: Bool, msg: String) =>
    if not cond then
      _env.err.print("FAIL: " + msg)
      _ok = false
    end

  fun ref _test_while() =>
    var count: U32 = 0
    while var x: U32; x = count; x < 3 do
      count = count + 1
    end
    _check(count == 3, "while count should be 3, got " + count.string())

  fun ref _test_while_and() =>
    var count: U32 = 0
    var active: Bool = true
    while active and (var x: U32; x = count; x < 2) do
      count = count + 1
    end
    _check(count == 2, "while-and count should be 2, got " + count.string())

  fun _mk_pair(b: Bool): ((U32, U32) | (U32, I32)) =>
    if b then
      (U32(11), U32(22))
    else
      (U32(33), I32(-44))
    end

  fun ref _test_union_tuple_destructure() =>
    let h: _Holder ref = _Holder
    var y: (U32 | I32) = U32(0)
    ((var b: _Holder; b = h; b).v, y) = _mk_pair(true)
    _check(h.v == 11, "variant 1 h.v should be 11")
    match y
    | let u: U32 => _check(u == 22, "variant 1 y should be 22")
    else
      _check(false, "variant 1 y should be U32")
    end

    ((var b2: _Holder; b2 = h; b2).v, y) = _mk_pair(false)
    _check(h.v == 33, "variant 2 h.v should be 33")
    match y
    | let i: I32 => _check(i == -44, "variant 2 y should be -44")
    else
      _check(false, "variant 2 y should be I32")
    end

  fun _match_num(
    v: ((U32, U32) | ((U32 | String), U32) | None),
    expected: U32)
    : Bool
  =>
    match v
    | ((var x: U32; x = expected; x) + 0, U32(2)) => true
    else
      false
    end

  fun ref _test_dynamic_match_numeric() =>
    let inline_hit: (U32, U32) = (U32(7), U32(2))
    let inline_miss: (U32, U32) = (U32(8), U32(2))
    let boxed_elem: (U32 | String) = U32(7)
    let boxed_miss_elem: (U32 | String) = U32(8)
    let boxed_hit: ((U32 | String), U32) = (boxed_elem, U32(2))
    let boxed_miss: ((U32 | String), U32) = (boxed_miss_elem, U32(2))

    _check(_match_num(inline_hit, 7), "numeric inline match should succeed")
    _check(not _match_num(inline_miss, 7), "numeric inline mismatch")
    _check(_match_num(boxed_hit, 7), "numeric boxed match should succeed")
    _check(not _match_num(boxed_miss, 7), "numeric boxed mismatch")

  fun _match_tag(
    v: ((_Tag, U32) | ((_Tag | String), U32) | None),
    expected: U32)
    : Bool
  =>
    match v
    | (_Tag((var x: U32; x = expected; x)), U32(2)) => true
    else
      false
    end

  fun ref _test_dynamic_match_constructor() =>
    let inline_hit: (_Tag, U32) = (_Tag(5), U32(2))
    let inline_miss: (_Tag, U32) = (_Tag(6), U32(2))
    let boxed_elem: (_Tag | String) = _Tag(5)
    let boxed_miss_elem: (_Tag | String) = _Tag(6)
    let boxed_hit: ((_Tag | String), U32) = (boxed_elem, U32(2))
    let boxed_miss: ((_Tag | String), U32) = (boxed_miss_elem, U32(2))

    _check(_match_tag(inline_hit, 5), "constructor inline match should succeed")
    _check(not _match_tag(inline_miss, 5), "constructor inline mismatch")
    _check(_match_tag(boxed_hit, 5), "constructor boxed match should succeed")
    _check(not _match_tag(boxed_miss, 5), "constructor boxed mismatch")
