use @iftype_jump_make_pair[_Pair \by_value\](x: I32)

struct _Pair
  var a: I32 = 0
  var b: I32 = 0

  new create(a': I32 = 0, b': I32 = 0) =>
    a = a'
    b = b'

class _Resource
  var disposed: Bool = false

  new ref create() =>
    None

  fun ref dispose() =>
    disposed = true

actor Main
  fun _if_cond[A](): USize =>
    if (iftype A <: U32 then return USize(2) else true end) then
      USize(0)
    else
      USize(1)
    end

  fun _while_ret[A](): USize =>
    while (iftype A <: U32 then return USize(10) else false end) do
      USize(0)
    else
      USize(11)
    end

  fun _while_break_val[A](): USize =>
    while (iftype A <: U32 then break USize(20) else false end) do
      USize(0)
    else
      USize(21)
    end

  fun _while_break_noval[A](): USize =>
    while (iftype A <: U32 then break else false end) do
      USize(0)
    else
      USize(31)
    end

  fun _repeat_cont[A](c: Bool): USize =>
    repeat
      if c then continue end
      return USize(40)
    until (iftype A <: U32 then break USize(42) else true end) else
      USize(41)
    end

  fun _repeat_inline[A](): USize =>
    repeat
      USize(50)
    until (iftype A <: U32 then return USize(52) else true end) end

  fun _match_guard[A](x: U32): USize =>
    match x
    | let y: U32 if (iftype A <: U32 then return USize(62) else y == 1 end) =>
      USize(60)
    else
      USize(61)
    end

  fun _match_pat[A](x: (U32 | String)): USize =>
    match x
    | (iftype A <: U32 then return USize(72) else U32(1) end) =>
      USize(70)
    else
      USize(71)
    end

  fun _try_then[A](b: Bool): USize =>
    try
      if b then error end
      USize(80)
    else
      USize(81)
    then
      iftype A <: U32 then return USize(82) else None end
    end

  fun _with_body[A](r: _Resource ref): USize =>
    let x =
      with res = r do
        iftype A <: U32 then return USize(92) else USize(90) end
      end
    x + 1

  fun _by_value_ffi[A](): USize =>
    let p =
      @iftype_jump_make_pair(
        iftype A <: U32 then return USize(102) else I32(49) end)
    (p.a + p.b).usize()

  new create(env: Env) =>
    var ok: Bool = true
    let check =
      {(name: String, got: USize, want: USize): Bool =>
        if got != want then
          env.out.print(
            "FAIL " + name + ": got " + got.string() + " want " + want.string())
          false
        else
          true
        end
      }

    ok = ok and check("if_cond[U32]", _if_cond[U32](), 2)
    ok = ok and check("if_cond[String]", _if_cond[String](), 0)
    ok = ok and check("while_ret[U32]", _while_ret[U32](), 10)
    ok = ok and check("while_ret[String]", _while_ret[String](), 11)
    ok = ok and check("while_break_val[U32]", _while_break_val[U32](), 20)
    ok = ok and check("while_break_val[String]", _while_break_val[String](), 21)
    ok = ok and check("while_break_noval[U32]", _while_break_noval[U32](), 31)
    ok =
      ok and check("while_break_noval[String]", _while_break_noval[String](), 31)
    ok = ok and check("repeat_cont[U32](true)", _repeat_cont[U32](true), 42)
    ok =
      ok and check("repeat_cont[String](true)", _repeat_cont[String](true), 41)
    ok = ok and check("repeat_cont[U32](false)", _repeat_cont[U32](false), 40)
    ok = ok and check("repeat_inline[U32]", _repeat_inline[U32](), 52)
    ok = ok and check("repeat_inline[String]", _repeat_inline[String](), 50)
    ok = ok and check("match_guard[U32]", _match_guard[U32](1), 62)
    ok = ok and check("match_guard[String](1)", _match_guard[String](1), 60)
    ok = ok and check("match_guard[String](2)", _match_guard[String](2), 61)
    ok = ok and check("match_pat[U32]", _match_pat[U32](U32(1)), 72)
    ok = ok and check("match_pat[String](1)", _match_pat[String](U32(1)), 70)
    ok = ok and check("match_pat[String](str)", _match_pat[String]("a"), 71)
    ok = ok and check("try_then[U32](false)", _try_then[U32](false), 82)
    ok = ok and check("try_then[U32](true)", _try_then[U32](true), 82)
    ok = ok and check("try_then[String](false)", _try_then[String](false), 80)
    ok = ok and check("try_then[String](true)", _try_then[String](true), 81)

    let r1 = _Resource
    ok = ok and check("with_body[U32]", _with_body[U32](r1), 92)
    if not r1.disposed then
      env.out.print("FAIL r1 not disposed")
      ok = false
    end

    let r2 = _Resource
    ok = ok and check("with_body[String]", _with_body[String](r2), 91)
    if not r2.disposed then
      env.out.print("FAIL r2 not disposed")
      ok = false
    end

    ok = ok and check("by_value_ffi[U32]", _by_value_ffi[U32](), 102)
    ok = ok and check("by_value_ffi[String]", _by_value_ffi[String](), 99)

    if ok then
      env.out.print("ok")
    else
      env.exitcode(1)
    end
