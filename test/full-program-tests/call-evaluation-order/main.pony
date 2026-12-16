// Verify call evaluation order: positional arguments left to right, then
// `where` named arguments in written order, then the receiver, then omitted
// callee defaults in parameter order (deferred until invocation for partial
// applications).

use @puts[I32](s: Pointer[U8] tag)

primitive _Log
  fun apply(msg: String) =>
    @puts(msg.cstring())

  fun u32(label: String, value: U32): U32 =>
    @puts(label.cstring())
    value

  fun fail(label: String): U32 ? =>
    @puts(label.cstring())
    error

trait _TraitWithWhere
  fun call_reordered(t: _Target ref): U32 =>
    t.f(
      where d = _Log.u32("trait_d", 4),
      a = _Log.u32("trait_a", 1))

class _TraitImpl is _TraitWithWhere

class _Target
  fun f(
    a: U32 = 10,
    b: U32 = 20,
    c: U32 = 30,
    d: U32 = 40): U32
  =>
    _Log(
      "f(" + a.string() + "," + b.string() + "," + c.string() + ","
        + d.string() + ")")
    a + b + c + d

  fun with_defaults(
    a: U32 = (_Log("def_a"); 10),
    b: U32 = (_Log("def_b"); 20),
    c: U32 = (_Log("def_c"); 30),
    d: U32 = (_Log("def_d"); 40))
  =>
    _Log(
      "wd(" + a.string() + "," + b.string() + "," + c.string() + ","
        + d.string() + ")")

  fun with_where_in_default(
    x: U32 = _Target.f(
      where c = _Log.u32("def_where_c", 3),
      a = _Log.u32("def_where_a", 1)))
  =>
    _Log("wwd(" + x.string() + ")")

  fun with_loc(
    loc: SourceLoc = __loc,
    a: U32 = (_Log("loc_def_a"); 1),
    b: U32 = (_Log("loc_def_b"); 2))
  =>
    _Log(
      "loc(" + (loc.line() > 0).string() + "," + a.string() + ","
        + b.string() + ")")

  fun ref update(
    idx: U32,
    opt: U32 = (_Log("update_def_opt"); 99),
    value: U32 = 0)
  =>
    _Log(
      "update(" + idx.string() + "," + opt.string() + "," + value.string()
        + ")")

  fun @bare_add(x: U32): U32 =>
    x + 1

class _CtorOrder
  let _field: U32 = (_Log("ctor_field"); 7)

  new create(
    a: U32 = (_Log("ctor_def_a"); 1),
    b: U32 = (_Log("ctor_def_b"); 2),
    c: U32 = (_Log("ctor_def_c"); 3))
  =>
    _Log("ctor_body(" + a.string() + "," + b.string() + "," + c.string() + ")")

class _GenericBox[A]
  let value: A

  new create(
    tag_val: U32 = (_Log("gb_def_tag"); 0),
    a': A)
  =>
    let _ = tag_val
    value = consume a'

actor _Worker
  new silent() => None

  new create(
    a: U32 = (_Log("actor_def_a"); 10),
    b: U32 = (_Log("actor_def_b"); 20))
  =>
    _Log("actor_ctor(" + a.string() + "," + b.string() + ")")
    _make_self("be_recv").act(where b = _Log.u32("be_b", 2))
    _make_self("bechain_recv").>act(where b = _Log.u32("bechain_b", 4))

  fun tag _make_self(label: String): _Worker tag =>
    _Log(label)
    this

  be act(
    a: U32 = (_Log("be_def_a"); 1),
    b: U32 = (_Log("be_def_b"); 2))
  =>
    _Log("act(" + a.string() + "," + b.string() + ")")

actor Main
  new create(env: Env) =>
    let _ = env
    let t: _Target ref = _Target
    let w0: _Worker tag = _Worker.silent()

    // 1. Reordered `where` named arguments before receiver (including
    //    consume/reassign across `where` arguments before receiver reads).
    _Log("== where order ==")
    _make_target(t, "recv_1").f(
      where c = _Log.u32("arg_c", 3),
      a = _Log.u32("arg_a", 1),
      b = _Log.u32("arg_b", 2),
      d = _Log.u32("arg_d", 4))
    var s0: String trn = recover String .> append("old") end
    _recv_str(t, s0).f(
      where b = _take_str(consume s0),
      a = (s0 = recover String .> append("new") end; U32(1)))

    // 2. Positional, `where`, receiver, then omitted callee defaults in param
    //    order (both TK_ARGORDER and non-TK_ARGORDER paths).
    _Log("== defaults after recv ==")
    _make_target(t, "recv_2").with_defaults(
      _Log.u32("arg_a", 1)
      where d = _Log.u32("arg_d", 4))
    _Log("-- positional only --")
    _make_target(t, "recv_pos_def").with_defaults(_Log.u32("pos_a", 1))
    _Log("-- zero arg --")
    _make_target(t, "recv_zero_def").with_defaults()
    _Log("-- in-order where --")
    _make_target(t, "recv_inorder_def").with_defaults(
      _Log.u32("io_a", 1)
      where b = _Log.u32("io_b", 2))

    // 3. Method chain with reordered `where` args and omitted defaults.
    _Log("== chain ==")
    _make_target(t, "recv_chain").>with_defaults(
      where d = _Log.u32("chain_d", 4),
      b = _Log.u32("chain_b", 2))

    // 4. Constructor: provided args, receiver side effects, omitted defaults,
    //    field initializer, then constructor body.
    _Log("== ctor ==")
    let c0: _CtorOrder ref = _CtorOrder(1, 2, 3)
    let c1 = _make_ctor(c0, "ctor_recv").create(
      where c = _Log.u32("ctor_c", 30))
    let _ = c1

    // 5. Index update: positional, value, receiver, then omitted default.
    _Log("== update ==")
    _make_target(t, "update_recv")(_Log.u32("update_idx", 5)) =
      _Log.u32("update_val", 6)

    // 6. Partial applications: bound args in written order, then receiver;
    //    omitted defaults stay deferred until the lambda runs.
    _Log("== partial ==")
    let p = _make_target(t, "partial_recv")~with_defaults(
      where d = _Log.u32("partial_d", 4),
      b = _Log.u32("partial_b", 2))
    _Log("-- call partial --")
    _make_fn(p, "partial_call_recv")()
    _Log("-- partial positional only --")
    let p_pos = _make_target(t, "p_pos_recv")~with_defaults(
      _Log.u32("p_pos_a", 1))
    p_pos()
    _Log("-- partial mixed --")
    let p_mix = _make_target(t, "p_mix_recv")~with_defaults(
      _Log.u32("p_mix_a", 1)
      where d = _Log.u32("p_mix_d", 4),
      b = _Log.u32("p_mix_b", 2))
    p_mix()
    _Log("-- partial consume/reassign --")
    var s: String trn = recover String .> append("old") end
    let p_cr = _recv_str(t, s)~f(
      where b = _take_str(consume s),
      a = (s = recover String .> append("new") end; U32(1)))
    p_cr()
    _Log("-- partial ctor --")
    let pc_type = _CtorOrder~create(
      where c = _Log.u32("pct_c", 30),
      a = _Log.u32("pct_a", 10))
    let _ = pc_type()
    let pc_none = _CtorOrder~create()
    let _ = pc_none()
    let pc_expr = _make_ctor(c0, "pce_recv")~create(
      where c = _Log.u32("pce_c", 30))
    let _ = pc_expr()

    // 7. Bare method partial applications: receiver expression, type name,
    //    and bare object receiver.
    _Log("== bare partial ==")
    let bf = _make_target(t, "bare_recv")~bare_add()
    _Log("-- call bare --")
    _Log("bare_res=" + bf(41).string())
    let bf_type = _Target~bare_add()
    _Log("bare_type=" + bf_type(41).string())
    let bf_obj = _make_bare(bf, "bare_obj_recv")~apply()
    _Log("bare_obj=" + bf_obj(41).string())

    // 8. Generic constructor with a `where` argument and an earlier default.
    _Log("== generic where ==")
    let gb = _GenericBox(where a' = _Log.u32("gb_a", 42))
    _Log("gb=" + gb.value.string())

    // 9. `= __loc` as param 0 across TK_ARGORDER and non-TK_ARGORDER paths.
    _Log("== loc default ==")
    _make_target(t, "loc_recv_where").with_loc(where b = _Log.u32("loc_b", 20))
    _make_target(t, "loc_recv_zero").with_loc()

    // 10. Trait provided method and default argument containing `where` calls.
    _Log("== trait and default where ==")
    _TraitImpl.call_reordered(t)
    _make_target(t, "wwd_recv").with_where_in_default()

    // 11. Erroring argument and receiver paths.
    _Log("== error paths ==")
    try
      _make_target(t, "err_arg_recv").with_defaults(
        where d = _Log.fail("err_arg_d")?,
        b = _Log.u32("err_arg_b", 2))
    else
      _Log("caught_arg")
    end
    try
      _fail_target("err_recv")?.with_defaults(
        where d = _Log.u32("err_recv_d", 4))
    else
      _Log("caught_recv")
    end
    try
      _fail_ctor("err_ctor_recv")?.create(
        where c = _Log.u32("err_ctor_c", 3))
    else
      _Log("caught_ctor_recv")
    end
    try
      _make_target(t, "uerr_arg_recv").with_defaults(
        where d = if true then _Log("uerr_arg"); error else 0 end,
        b = _Log.u32("uerr_b", 2))
    else
      _Log("caught_uarg")
    end
    try
      (if true then _Log("uerr_recv"); error else t end).with_defaults(
        where d = _Log.u32("uerr_recv_d", 4))
    else
      _Log("caught_urecv")
    end

    // 12. Actor constructor, behavior, and behavior chain (must be last for
    //     deterministic actor scheduling order).
    _Log("== actor ==")
    _make_worker(w0, "actor_ctor_recv").create(
      where b = _Log.u32("actor_ctor_b", 2))

  fun _make_target(t: _Target ref, label: String): _Target ref =>
    _Log(label)
    t

  fun _fail_target(label: String): _Target ref ? =>
    _Log(label)
    error

  fun _make_ctor(c: _CtorOrder ref, label: String): _CtorOrder ref =>
    _Log(label)
    c

  fun _fail_ctor(label: String): _CtorOrder ref ? =>
    _Log(label)
    error

  fun _make_fn[F](f: F, label: String): F =>
    _Log(label)
    consume f

  fun _make_bare(f: @{(U32): U32}, label: String): @{(U32): U32} =>
    _Log(label)
    f

  fun _make_worker(w: _Worker tag, label: String): _Worker tag =>
    _Log(label)
    w

  fun _take_str(s: String trn): U32 =>
    _Log("take=" + consume s)
    2

  fun _recv_str(t: _Target ref, s: String box): _Target ref =>
    _Log("recv=" + s)
    t
