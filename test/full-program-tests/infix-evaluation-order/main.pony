// Tests evaluation order for infix binary operators, explicit operator calls,
// and unreified static Bool short-circuiting.

use @puts[I32](s: Pointer[U8] tag)

primitive _Log
  fun apply(env: Env, msg: String) =>
    @puts(msg.cstring())

  fun u(msg: String, v: U64): U64 =>
    @puts(msg.cstring())
    v

class _UserNum
  let _env: Env
  let _v: U64

  new create(env: Env, v: U64) =>
    _env = env
    _v = v

  fun add(x: U64, d: U64 = 0): U64 =>
    _Log(_env, "user.add:" + _v.string() + "+" + x.string() + "+" + d.string())
    _v + x + d

  fun sub(a: U64, b: U64): U64 =>
    _Log(_env, "user.sub:" + a.string() + "," + b.string())
    _v - a - b

class _CtorOp
  let _env: Env

  new create(env: Env) =>
    _env = env

  new add(env: Env, x: U64) =>
    _env = env
    _Log(_env, "ctor.add:" + x.string())

class _Callable
  let _env: Env

  new create(env: Env) =>
    _env = env

  fun apply(x: U64): U64 =>
    _Log(_env, "callable.apply:" + x.string())
    x

class _HasAddField
  let _env: Env
  let add: _Callable

  new create(env: Env) =>
    _env = env
    add = _Callable(env)

trait _AddTrait
  fun add(x: U64): U64

class _TraitImpl is _AddTrait
  let _env: Env

  new create(env: Env) =>
    _env = env

  fun add(x: U64): U64 =>
    _Log(_env, "trait.add:" + x.string())
    x

interface _DefaultAdd
  fun add(x: U64 = 99): U64

interface val _SideDefaultAdd
  fun box add(x: U64 = _Log.u("sdef.u64.D", 9)): U64

class _SideDefaultNum
  let _env: Env

  new create(env: Env) =>
    _env = env

  fun add(x: U64, d: U64 = _Log.u("sdef.in.D", 7)): U64 =>
    _Log(_env, "sdef.body:" + x.string() + "+" + d.string())
    x + d

class val _Never
  new val _none() => None

class _SpecFoo
  var v: U64 = 1

class _SpecCell[T]
  let x: T

  new create(x': T) =>
    x = consume x'

class _SpecHolder[A]
  fun box add(a: A): (U64 | String) =>
    "default"

  fun box add(a: A): U64 iftype A <: _SpecCell[this->_SpecFoo ref] ref =>
    42

class _DefaultAddImpl is _DefaultAdd
  let _env: Env

  new create(env: Env) =>
    _env = env

  fun add(x: U64 = 99): U64 =>
    _Log(_env, "defadd.add:" + x.string())
    x

interface val _HasAnd[A: Any #read]
  fun box op_and(y: A): Bool

interface val _HasWideAnd
  fun box op_and(y: Bool): Any val
  fun box op_or(y: Bool): Any val

interface val _HasWideAddI16
  fun box add(y: I16): Any val

interface val _TagA
interface val _TagB

type _MyBool is Bool

class _CustomLogic
  let _env: Env

  new create(env: Env) =>
    _env = env

  fun op_and(y: U64): Bool =>
    _Log(_env, "custom.op_and:" + y.string())
    false

  fun op_or(y: U64): Bool =>
    _Log(_env, "custom.op_or:" + y.string())
    true

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    _test_builtin_infix()
    _test_builtin_explicit()
    _test_user_and_ctor_infix()
    _test_callable_field()
    _test_trait_and_generic()
    _test_static_short_circuit()
    _test_generic_no_short_circuit()
    _test_edge_cases()

  fun _u(tag_name: String, v: U64): U64 =>
    _Log(_env, tag_name)
    v

  fun _b(tag_name: String, v: Bool): Bool =>
    _Log(_env, tag_name)
    v

  fun _make_user(tag_name: String, v: U64): _UserNum =>
    _Log(_env, tag_name)
    _UserNum(_env, v)

  fun _make_ctor(tag_name: String): _CtorOp =>
    _Log(_env, tag_name)
    _CtorOp(_env)

  fun _make_has_field(tag_name: String): _HasAddField =>
    _Log(_env, tag_name)
    _HasAddField(_env)

  fun _make_trait(tag_name: String): _AddTrait =>
    _Log(_env, tag_name)
    _TraitImpl(_env)

  fun _make_defadd(tag_name: String): _DefaultAdd =>
    _Log(_env, tag_name)
    _DefaultAddImpl(_env)

  fun _make_custom(tag_name: String): _CustomLogic =>
    _Log(_env, tag_name)
    _CustomLogic(_env)

  fun _test_builtin_infix() =>
    _Log(_env, "-- builtin infix --")
    let a = _u("add.L", 10) + _u("add.R", 5)
    let b = _u("sub.L", 10) - _u("sub.R", 3)
    let c = _u("eq.L", 2) == _u("eq.R", 2)
    let d = _u("ge.L", 3) >= _u("ge.R", 2)
    let e = _u("shl.L", 1) << _u("shl.R", 2)
    let f = _u("u64and.L", 0) and _u("u64and.R", 1)
    let g = _u("u64or.L", 1) or _u("u64or.R", 2)
    let h = _b("bxor.L", true) xor _b("bxor.R", false)
    _Log(_env, a.string() + "," + b.string() + "," + c.string() + "," +
      d.string() + "," + e.string() + "," + f.string() + "," + g.string() +
      "," + h.string())

  fun _test_builtin_explicit() =>
    _Log(_env, "-- builtin explicit --")
    let a = _u("e.add.L", 10).add(_u("e.add.R", 5))
    let b = _u("e.sub.L", 10).sub(_u("e.sub.R", 3))
    let c = _u("e.eq.L", 2).eq(_u("e.eq.R", 2))
    let d = _u("e.ge.L", 3).ge(_u("e.ge.R", 2))
    let e = _b("e.and.L", false).op_and(_b("e.and.R", true))
    let f = _b("e.or.L", true).op_or(_b("e.or.R", false))
    let g = _b("e.xor.L", true).op_xor(_b("e.xor.R", false))
    _Log(_env, a.string() + "," + b.string() + "," + c.string() + "," +
      d.string() + "," + e.string() + "," + f.string() + "," + g.string())

  fun _test_user_and_ctor_infix() =>
    _Log(_env, "-- user and ctor infix --")
    let r1 = _make_user("u.add.L", 10) + _u("u.add.R", 2)
    let r2 = _make_user("u.sub.L", 20) - (_u("u.sub.R1", 3), _u("u.sub.R2", 4))
    let r3 = _make_user("u.eadd.L", 10).add(_u("u.eadd.R", 2))
    let r4 = _make_ctor("ctor.L") + (_env, _u("ctor.R", 7))
    let r5 = _make_defadd("defadd.L").add()
    let r6 = _make_custom("cust.and.L") and _u("cust.and.R", 1)
    let r7 = _make_custom("cust.or.L") or _u("cust.or.R", 2)
    _Log(_env, r1.string() + "," + r2.string() + "," + r3.string() + "," +
      r5.string() + "," + r6.string() + "," + r7.string())
    let _ = r4

  fun _test_callable_field() =>
    _Log(_env, "-- callable field --")
    let r = _make_has_field("field.L") + _u("field.R", 42)
    _Log(_env, r.string())

  fun _gen_add[T: _AddTrait](
    mk_l: {(): T},
    mk_r: {(): U64})
  =>
    let r1 = mk_l() + mk_r()
    let r2 = mk_l().add(mk_r())
    _Log(_env, r1.string() + "," + r2.string())

  fun _test_trait_and_generic() =>
    _Log(_env, "-- trait and generic --")
    let r1 = _make_trait("tr.in.L") + _u("tr.in.R", 1)
    let r2 = _make_trait("tr.ex.L").add(_u("tr.ex.R", 2))
    _Log(_env, r1.string() + "," + r2.string())
    let env = _env
    _gen_add[_AddTrait](
      {(): _AddTrait =>
        _Log(env, "gen.L")
        _TraitImpl(env)
      },
      {(): U64 =>
        _Log(env, "gen.R")
        3
      })

  fun _sc_bounded[T: Bool](l: {(): T}, r: {(): Bool}): Bool =>
    l() and r()

  fun _sc_union(
    l: {(): ((Bool & _TagA) | (Bool & _TagB))},
    r: {(): ((Bool & _TagA) | (Bool & _TagB))})
    : Bool
  =>
    l() and r()

  fun _sc_wide(l: {(): (Bool & _HasWideAnd)}, r: {(): Bool}): Any val =>
    l() or r()

  fun _sc_iftype[T](l: {(): T}, r: {(): Bool}): Bool =>
    iftype T <: Bool then
      l() and r()
    else
      false
    end

  fun _test_static_short_circuit() =>
    _Log(_env, "-- static short circuit --")
    let r1 = _b("sc.and.f.L", false) and _b("sc.and.f.R", true)
    let r2 = _b("sc.and.t.L", true) and _b("sc.and.t.R", false)
    let r3 = _b("sc.or.t.L", true) or _b("sc.or.t.R", false)
    let r4 = _b("sc.or.f.L", false) or _b("sc.or.f.R", true)

    let a_l: _MyBool = _b("alias.L", false)
    let r5 = a_l and _b("alias.R", true)

    let env = _env
    let r6 = _sc_bounded[Bool](
      {(): Bool => _Log(env, "bound.L"); false },
      {(): Bool => _Log(env, "bound.R"); true })

    let r7 = _sc_iftype[Bool](
      {(): Bool => _Log(env, "iftype.L"); false },
      {(): Bool => _Log(env, "iftype.R"); true })

    let r8 = _sc_union(
      {(): ((Bool & _TagA) | (Bool & _TagB)) =>
        _Log(env, "union.f.L")
        false
      },
      {(): ((Bool & _TagA) | (Bool & _TagB)) =>
        _Log(env, "union.f.R")
        true
      })

    let r9 = _sc_union(
      {(): ((Bool & _TagA) | (Bool & _TagB)) =>
        _Log(env, "union.t.L")
        true
      },
      {(): ((Bool & _TagA) | (Bool & _TagB)) =>
        _Log(env, "union.t.R")
        true
      })

    let r10 = _sc_wide(
      {(): (Bool & _HasWideAnd) => _Log(env, "wide.L"); true },
      {(): Bool => _Log(env, "wide.R"); false })

    _Log(_env, r1.string() + "," + r2.string() + "," + r3.string() + "," +
      r4.string() + "," + r5.string() + "," + r6.string() + "," + r7.string() +
      "," + r8.string() + "," + r9.string())
    match r10
    | let b: Bool => _Log(_env, "wide=" + b.string())
    end

  fun _generic_and[T: _HasAnd[Bool]](l: {(): T}, r: {(): Bool}): Bool =>
    l() and r()

  fun _generic_wide_and[T: _HasWideAnd](l: {(): T}, r: {(): Bool}): Any val =>
    l() and r()

  fun _test_generic_no_short_circuit() =>
    _Log(_env, "-- generic no short circuit --")
    let env = _env
    let r1 = _generic_and[Bool](
      {(): Bool => _Log(env, "gand.L"); false },
      {(): Bool => _Log(env, "gand.R"); true })
    let r2 = _generic_wide_and[Bool](
      {(): Bool => _Log(env, "gwand.L"); false },
      {(): Bool => _Log(env, "gwand.R"); true })
    _Log(_env, r1.string())
    match r2
    | let b: Bool => _Log(_env, "gwand=" + b.string())
    end

  fun _gen_side_def_add[T: _SideDefaultAdd](mk_l: {(): T}): U64 =>
    mk_l().add()

  fun _iftype_jump_add[A](x: U64): U64 =>
    x + (iftype A <: U64 then return 99 else U64(1) end)

  fun _iftype_jump_sc[A](flag: Bool): Bool =>
    flag and (iftype A <: U64 then return true else false end)

  fun _uninhabited_sc(x: (_HasWideAnd & Bool & _Never val)): Any val =>
    x and true

  fun _make_uninhabited(): (_HasWideAnd & Bool & _Never val) ? =>
    error

  fun _add_wide_match[T: _HasWideAddI16](a: T, b: I16) =>
    match a + b
    | let x: I16 val => _Log(_env, "match.wide=" + x.string())
    else
      _Log(_env, "match.wide=else")
    end

  fun _test_edge_cases() =>
    _Log(_env, "-- edge cases --")
    let env = _env

    // Direct match on widened inlined operator with I16 tag reached first.
    let tag_i: I16 tag = 0
    let _ = tag_i
    _add_wide_match[I16](10, 20)

    // Reach uninhabited intersection short-circuit call.
    try
      let _ = _uninhabited_sc(_make_uninhabited()?)
    end

    // Non-short-circuiting boxed union RHS and non-deciding constant LHS with
    // boxed RHS.
    let boxed_b: ((Bool & _TagA) | (Bool & _TagB)) = true
    let boxed_u: ((U64 & _TagA) | (U64 & _TagB)) = U64(5)
    let b1 = true.op_and(boxed_b)
    let b2 = true xor boxed_b
    let u1 = U64(1) + boxed_u
    let b3 = true and boxed_b
    let b4 = false or boxed_b
    _Log(_env, b1.string() + "," + b2.string() + "," + u1.string() + "," +
      b3.string() + "," + b4.string())

    // Omitted default with side effect runs after receiver and provided RHS.
    let s1 = (_Log(_env, "sdef.in.L"); _SideDefaultNum(_env)) +
      _u("sdef.in.R", 1)

    // Generic _SideDefaultAdd instantiated with U64 evaluates receiver before
    // omitted default.
    let s2 = _gen_side_def_add[U64]({(): U64 => _Log(env, "sdef.u64.L"); 1 })
    _Log(_env, s1.string() + "," + s2.string())

    // Generic iftype jumping operands in + and short-circuit and.
    let j1 = _iftype_jump_add[U64](10)
    let j2 = _iftype_jump_add[String](10)
    let j3 = _iftype_jump_sc[U64](true)
    let j4 = _iftype_jump_sc[U64](false)
    let j5 = _iftype_jump_sc[String](true)
    _Log(_env, j1.string() + "," + j2.string() + "," + j3.string() + "," +
      j4.string() + "," + j5.string())

    // Aliased trn field infix receiver dispatches to box iftype specialization.
    let h: _SpecHolder[_SpecCell[_SpecFoo box] ref] trn =
      recover _SpecHolder[_SpecCell[_SpecFoo box] ref] end
    let cell: _SpecCell[_SpecFoo box] ref =
      _SpecCell[_SpecFoo box](_SpecFoo)
    var holder_box = _SpecFieldBox(consume h)
    match holder_box.run(cell)
    | let n: U64 => _Log(_env, "spec=" + n.string())
    | let s: String => _Log(_env, "spec=" + s)
    end

class _SpecFieldBox
  var _h: _SpecHolder[_SpecCell[_SpecFoo box] ref] trn

  new create(h: _SpecHolder[_SpecCell[_SpecFoo box] ref] trn) =>
    _h = consume h

  fun ref run(c: _SpecCell[_SpecFoo box] ref): (U64 | String) =>
    _h + c
