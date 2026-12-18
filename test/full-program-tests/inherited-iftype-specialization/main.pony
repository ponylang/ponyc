use @pony_exitcode[None](code: I32)

trait val _T1[A: Any val]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: U8 => 1

primitive _C1 is _T1[U8]
  fun f(): U8 => 2

trait val _T2[A: Any val]
  fun f[B: Any val](): U8 => 0
  fun f[B: Any val](): U8 iftype B <: U16 => 10
  fun f[B: Any val](): U8 iftype A <: U8 and B <: U8 => 1

primitive _C2 is _T2[U8]
  fun f[B: Any val](): U8 iftype B <: U8 => 2

trait val _TReplaceOrder[A: Any val]
  fun pick[B: Any val, C: Any val](): U8 => 0
  fun pick[B: Any val, C: Any val](): U8 iftype B <: U8 => 10
  fun pick[B: Any val, C: Any val](): U8 iftype A <: U8 and C <: U8 => 1

primitive _CReplaceOrder is _TReplaceOrder[U8]
  fun pick[B: Any val, C: Any val](): U8 iftype C <: U8 => 2

trait val _TPromoted[A: Any val]
  fun get(x: A, bonus: U8 = 3): U8 => bonus
  fun get(x: A, bonus: U8 = 5): U8 iftype A <: U8 => x + bonus

primitive _CPromoted is _TPromoted[U8]

trait val _TKeepPromoted[A: Any val]
  fun pick[B: Any val](): U8 => 0
  fun pick[B: Any val](): U8 iftype A <: U8 => 1

primitive _CKeepPromoted is _TKeepPromoted[U8]
  fun pick[B: Any val](): U8 iftype B <: U16 => 2

trait val _SubT1 is _T1[U8]

primitive _CSubT1 is _SubT1

primitive _CSubT1Override is _SubT1
  fun f(): U8 => 3

trait val _TOrDrop[A: Any val]
  fun check[B: (U8 | U16)](b: B): U8 => 0
  fun check[B: (U8 | U16)](b: B): U8 iftype B <: A val or B <: U8 =>
    iftype B <: U8 then b + 1 else 99 end

primitive _COrDrop is _TOrDrop[String]

interface val _IGuarded[A: Any val]
  fun only_u8(): U8 iftype A <: U8

interface val _IGuardedWithMethod[A: Any val]
  fun ok(): U8
  fun only_u8(): U8 iftype A <: U8

primitive _EmptyGuarded

primitive _HasOk
  fun ok(): U8 => 7

primitive _HasOnlyU8
  fun only_u8(): U8 => 19

trait val _TTrueAfterUndec[X: Any val]
  fun f[B: Any val](): (U8 | String)
  fun f[B: Any val](): String iftype B <: U8 => "u8"
  fun f[B: Any val](): U8 iftype X <: U8 => 42

primitive _CTrueAfterUndec is _TTrueAfterUndec[U8]

actor _Sink
  be ping() => None

trait _T3[A: Any val]
  fun _final() => None
  fun _final() iftype A <: U8 => _Sink.ping()

class _C3 is _T3[U16]

actor Main
  new create(env: Env) =>
    // _C1: local unguarded override replaces promoted true specialization.
    let t1: _T1[U8] = _C1
    if (_C1.f() != 2) or (t1.f() != 2) then
      @pony_exitcode(1)
      return
    end

    // _C2: local B <: U8 replaces simplified A <: U8 and B <: U8.
    let t2: _T2[U8] = _C2
    if (_C2.f[U8]() != 2) or (t2.f[U8]() != 2) or
      (_C2.f[U16]() != 10) or (t2.f[U16]() != 10) or
      (_C2.f[String]() != 0) or (t2.f[String]() != 0)
    then
      @pony_exitcode(2)
      return
    end

    // _CReplaceOrder: local C <: U8 replaces A <: U8 and C <: U8 in place
    // behind B <: U8, so pick[U8, U8]() still dispatches to B <: U8 (10).
    let tro: _TReplaceOrder[U8] = _CReplaceOrder
    if (_CReplaceOrder.pick[U8, U8]() != 10) or
      (tro.pick[U8, U8]() != 10) or
      (_CReplaceOrder.pick[String, U8]() != 2) or
      (tro.pick[String, U8]() != 2) or
      (_CReplaceOrder.pick[String, String]() != 0) or
      (tro.pick[String, String]() != 0)
    then
      @pony_exitcode(3)
      return
    end

    // Promoted true specialization with no local override keeps its body and
    // default argument.
    let tp: _TPromoted[U8] = _CPromoted
    if (_CPromoted.get(4) != 9) or (tp.get(4) != 9) then
      @pony_exitcode(4)
      return
    end

    // Single local specialization keeps promoted true effective default.
    let tkp: _TKeepPromoted[U8] = _CKeepPromoted
    if (_CKeepPromoted.pick[U16]() != 2) or (tkp.pick[U16]() != 2) or
      (_CKeepPromoted.pick[String]() != 1) or (tkp.pick[String]() != 1)
    then
      @pony_exitcode(5)
      return
    end

    // Multi-level inheritance through _SubT1 is _T1[U8], with and without a
    // local override.
    let sub: _T1[U8] = _CSubT1
    let sub_override: _T1[U8] = _CSubT1Override
    if (_CSubT1.f() != 1) or (sub.f() != 1) or
      (_CSubT1Override.f() != 3) or (sub_override.f() != 3)
    then
      @pony_exitcode(6)
      return
    end

    // Or-guard dropping false clause 0 keeps surviving clause 1 working.
    let tor: _TOrDrop[String] = _COrDrop
    if (_COrDrop.check[U8](6) != 7) or (tor.check[U8](6) != 7) or
      (_COrDrop.check[U16](6) != 0) or (tor.check[U16](6) != 0)
    then
      @pony_exitcode(7)
      return
    end

    // Empty interface after dropping a false standalone guarded method.
    let ig: _IGuarded[U16] = _EmptyGuarded
    if not _accept_guarded(ig) then
      @pony_exitcode(8)
      return
    end

    let any_empty: Any val = _EmptyGuarded
    let matched_empty =
      match any_empty
      | let m: _IGuarded[U16] => m is _EmptyGuarded
      end
    if not matched_empty then
      @pony_exitcode(9)
      return
    end

    let igm: _IGuardedWithMethod[U16] = _HasOk
    let any_ok: Any val = _HasOk
    let matched_ok: U8 =
      match any_ok
      | let m: _IGuardedWithMethod[U16] => m.ok()
      else
        0
      end
    if (igm.ok() != 7) or (matched_ok != 7) then
      @pony_exitcode(10)
      return
    end

    let ig_active: _IGuarded[U8] = _HasOnlyU8
    let any_u8: Any val = _HasOnlyU8
    let matched_u8: U8 =
      match any_u8
      | let m: _IGuarded[U8] => m.only_u8()
      else
        0
      end
    if (ig_active.only_u8() != 19) or (matched_u8 != 19) then
      @pony_exitcode(11)
      return
    end

    let rejected_empty =
      match any_empty
      | let m: _IGuarded[U8] => false
      else
        true
      end
    if not rejected_empty then
      @pony_exitcode(12)
      return
    end

    // Object literal inheriting a parameterized trait overrides its promoted
    // true specialization at runtime.
    let obj: _T1[U8] =
      object val is _T1[U8]
        fun f(): U8 => 2
      end
    if obj.f() != 2 then
      @pony_exitcode(13)
      return
    end

    // Retained true specialization after an incompatible earlier undecided
    // specialization dispatches even when the unreachable default is abstract.
    let ttau: _TTrueAfterUndec[U8] = _CTrueAfterUndec
    let r1 =
      match _CTrueAfterUndec.f[U8]()
      | "u8" => true
      else
        false
      end
    let r2 =
      match _CTrueAfterUndec.f[String]()
      | U8(42) => true
      else
        false
      end
    let r3 =
      match ttau.f[U8]()
      | "u8" => true
      else
        false
      end
    let r4 =
      match ttau.f[String]()
      | U8(42) => true
      else
        false
      end
    if not (r1 and r2 and r3 and r4) then
      @pony_exitcode(14)
      return
    end

    // _C3 inherits _T3[U16] without the false sending _final specialization.
    let c3 = _C3
    let _ = c3

  fun _accept_guarded(x: _IGuarded[U16]): Bool =>
    x is _EmptyGuarded
