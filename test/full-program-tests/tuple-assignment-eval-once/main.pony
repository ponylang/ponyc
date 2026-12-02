use @pony_exitcode[None](code: I32)

type _PairUnion is ((String iso^, String iso^) | (String iso^, U32))

class _Holder
  var f: String iso

  new create(s: String iso) =>
    f = consume s

class _Box
  let v: U32

  new create(v': U32) =>
    v = v'

class _Embedded
  embed a: _Box
  embed b: _Box

  new create() =>
    (a, b) = (_Box(10), _Box(20))

actor Main
  var _count: USize = 0
  var _field: String iso = recover String .> append("f0") end
  let _h1: _Holder = _Holder(recover String .> append("h1") end)
  let _h2: _Holder = _Holder(recover String .> append("h2") end)

  fun ref _next(): _Holder ref =>
    _count = _count + 1
    if (_count % 2) == 1 then _h1 else _h2 end

  fun _mk_union(b: Bool): _PairUnion =>
    if b then
      (recover String .> append("u1") end, recover String .> append("u2") end)
    else
      (recover String .> append("u3") end, U32(7))
    end

  fun _mk_str_union(b: Bool)
    : ((String iso^, String iso^) | (String iso^, None))
  =>
    if b then
      (recover String .> append("s1") end, recover String .> append("s2") end)
    else
      (recover String .> append("s3") end, None)
    end

  fun _mk_int_union(b: Bool): ((U32, U32) | (I32, U32)) =>
    if b then (U32(1), U32(2)) else (I32(3), U32(4)) end

  fun ref _check_repeated_iso(): Bool =>
    var y: String iso = recover String .> append("y0") end
    let p: (String iso, String iso) =
      ((y, y) = (recover String .> append("y1") end,
        recover String .> append("y2") end))
    (let a: String iso, let b: String iso) = consume p
    a.append("-mut")
    let a': String val = consume a
    let b': String val = consume b
    let y': String val = y = recover String end
    (a' isnt b') and (a' == "y0-mut") and (b' == "y1") and (y' == "y2")

  fun ref _check_repeated_trn(): Bool =>
    var t: String trn = recover trn String .> append("t0") end
    let p: (String trn, String trn) =
      ((t, t) = (recover trn String .> append("t1") end,
        recover trn String .> append("t2") end))
    (let a: String trn, let b: String trn) = consume p
    let a_val: String val = consume a
    b.append("-mut")
    let b_val: String val = consume b
    let t_val: String val = t = recover trn String end
    (a_val isnt b_val) and (a_val == "t0") and (b_val == "t1-mut") and
      (t_val == "t2")

  fun ref _check_repeated_fields(): Bool =>
    let p1: (String iso, String iso) =
      ((_field, _field) = (recover String .> append("f1") end,
        recover String .> append("f2") end))
    (let a: String iso, let b: String iso) = consume p1
    a.append("!")
    let a': String val = consume a
    let b': String val = consume b

    let p2: (String iso, String iso) =
      ((this._field, _field) = (recover String .> append("f3") end,
        recover String .> append("f4") end))
    (let c: String iso, let d: String iso) = consume p2
    c.append("!")
    let c': String val = consume c
    let d': String val = consume d
    let cur: String val = _field = recover String end

    (a' isnt b') and (a' == "f0!") and (b' == "f1") and
      (c' isnt d') and (c' == "f2!") and (d' == "f3") and (cur == "f4")

  fun ref _check_nested_and_aliased(): Bool =>
    var y: String iso = recover String .> append("n0") end
    var z: String iso = recover String .> append("z0") end
    let p: (String iso, (String iso, String iso)) =
      ((y, (y, z)) = (recover String .> append("n1") end,
        (recover String .> append("n2") end,
          recover String .> append("z1") end)))
    (let a: String iso, (let b: String iso, let c: String iso)) = consume p
    a.append("-a")
    b.append("-b")
    let a': String val = consume a
    let b': String val = consume b
    let c': String val = consume c
    let y': String val = y = recover String end
    let z': String val = z = recover String end

    let c1 = _Holder(recover String .> append("a0") end)
    let c2 = c1
    let q: (String iso, String iso) =
      ((c1.f, c2.f) = (recover String .> append("a1") end,
        recover String .> append("a2") end))
    (let q1: String iso, let q2: String iso) = consume q
    q1.append("-q")
    let q1': String val = consume q1
    let q2': String val = consume q2
    let rem: String val = c1.f = recover String end

    (a' isnt b') and (a' == "n0-a") and (b' == "n1-b") and (c' == "z0") and
      (y' == "n2") and (z' == "z1") and (q1' isnt q2') and
      (q1' == "a0-q") and (q2' == "a1") and (rem == "a2")

  fun ref _check_receiver_eval_once(): Bool =>
    var z: U8 = 0
    _count = 0
    (let old_f: String iso, let old_z: U8) =
      ((_next().f, z) = (recover String .> append("new1") end, U8(1)))
    old_f.append("-mut")
    let old_f': String val = consume old_f
    let c1 = _count
    let h1_after = _h1.f.clone()
    let h2_after = _h2.f.clone()

    (_next().f, z) = (recover String .> append("new2") end, U8(2))
    let c2 = _count
    let h2_after2 = _h2.f.clone()

    (_next().f, _) = (recover String .> append("new3") end, U8(3))
    let c3 = _count
    (_next().f, (z, _)) = (recover String .> append("new4") end, (U8(4), U8(5)))
    let c4 = _count

    (c1 == 1) and (old_z == 0) and (old_f' == "h1-mut") and
      (h1_after == "new1") and (h2_after == "h2") and (c2 == 2) and
      (h2_after2 == "new2") and (c3 == 3) and (c4 == 4) and (z == 4)

  fun ref _check_union_and_control_flow(pick: Bool): Bool =>
    var y: (String iso | None) = recover String .> append("v0") end
    let pu: ((String iso | None), (String iso | None)) =
      ((y, y) = _mk_str_union(pick))
    (let u1: (String iso | None), let u2: (String iso | None)) = consume pu
    let u_ok =
      if pick then
        match (consume u1, consume u2, y = None)
        | (let a: String iso, let b: String iso, let c: String iso) =>
          a.append("!")
          let a': String val = consume a
          let b': String val = consume b
          let c': String val = consume c
          (a' isnt b') and (a' == "v0!") and (b' == "s1") and (c' == "s2")
        else
          false
        end
      else
        match (consume u1, consume u2, y = None)
        | (let a: String iso, let b: String iso, None) =>
          a.append("!")
          let a': String val = consume a
          let b': String val = consume b
          (a' isnt b') and (a' == "v0!") and (b' == "s3")
        else
          false
        end
      end

    var s: String iso = recover String .> append("t0") end
    var v: (String iso | U32) = U32(9)
    let h_a = _Holder(recover String .> append("ha") end)
    let h_b = _Holder(recover String .> append("hb") end)
    (let old_h: String iso, let old_v: (String iso | U32)) =
      (((if pick then h_a else h_b end).f, v) = _mk_union(pick))
    let old_h': String val = consume old_h
    let h_ok =
      if pick then
        (old_h' == "ha") and (h_a.f.clone() == "u1") and (h_b.f.clone() == "hb")
      else
        (old_h' == "hb") and (h_b.f.clone() == "u3") and (h_a.f.clone() == "ha")
      end
    let v_ok =
      if pick then
        match (consume old_v, v = U32(0))
        | (let a: U32, let b: String iso) =>
          let b': String val = consume b
          (a == 9) and (b' == "u2")
        else
          false
        end
      else
        match (consume old_v, v = U32(0))
        | (let a: U32, let b: U32) => (a == 9) and (b == 7)
        else
          false
        end
      end

    var n_head: String iso = recover String .> append("nh0") end
    var n_elem: (String iso | U32) = U32(4)
    let nested_old: (String iso, (String iso, (String iso | U32))) =
      ((n_head, (s, n_elem)) =
        (recover String .> append("nh1") end, _mk_union(pick)))
    (let oh: String iso, (let os: String iso, let oe: (String iso | U32))) =
      consume nested_old
    let oh': String val = consume oh
    let os': String val = consume os
    let nh_new: String val = n_head = recover String end
    let s_new: String val = s = recover String end
    let oe_ok = match consume oe
    | let x: U32 => x == 4
    else
      false
    end
    let n_elem_ok =
      if pick then
        match (n_elem = U32(0))
        | let x: String iso =>
          let x': String val = consume x
          (s_new == "u1") and (x' == "u2")
        else
          false
        end
      else
        match (n_elem = U32(0))
        | let x: U32 => (s_new == "u3") and (x == 7)
        else
          false
        end
      end

    // Bool element in tuple assignment result (i1 <-> mem_type cast).
    var flag = true
    var num: U32 = 11
    (let old_flag: Bool, let old_num: U32) = ((flag, num) = (false, U32(22)))

    (let la, let lb) = _mk_union(pick)
    let la': String val = consume la
    let l_ok =
      if pick then
        match consume lb
        | let x: String iso =>
          let x': String val = consume x
          (la' == "u1") and (x' == "u2")
        else
          false
        end
      else
        match consume lb
        | let x: U32 => (la' == "u3") and (x == 7)
        else
          false
        end
      end

    var dc_x: U32 = 0
    (let _: (U32 | None), dc_x) = (U32(1), U32(2))
    let dc1_ok = dc_x == 2
    (let _: ((U32 | I32), U32), dc_x) = (_mk_int_union(pick), U32(5))
    let dc2_ok = dc_x == 5

    let emb = _Embedded

    u_ok and h_ok and v_ok and (oh' == "nh0") and (os' == "t0") and
      (nh_new == "nh1") and oe_ok and n_elem_ok and
      old_flag and (not flag) and (old_num == 11) and (num == 22) and
      l_ok and dc1_ok and dc2_ok and (emb.a.v == 10) and (emb.b.v == 20)

  new create(env: Env) =>
    let runtime_true = env.args.size() > 0
    if _check_repeated_iso() and _check_repeated_trn() and
      _check_repeated_fields() and _check_nested_and_aliased() and
      _check_receiver_eval_once() and
      _check_union_and_control_flow(runtime_true) and
      _check_union_and_control_flow(not runtime_true)
    then
      @pony_exitcode(1)
    end
