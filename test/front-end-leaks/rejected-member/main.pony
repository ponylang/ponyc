class _Ref
  fun ref m(): U8 => 1
  fun ref eq(that: U8): Bool => true

class _Box
  fun box m(): U8 => 1
  fun box eq(that: U8): Bool => true

interface _IVal
  fun val m(): U8

interface _IRef
  fun ref m(): U8

interface _IBox
  fun box m(): U8

interface _INoM
  fun box other(): U8

type _Both is (_IRef ref & _IVal ref)

interface _IRefEq
  fun ref eq(that: U8): Bool

interface _IValEq
  fun val eq(that: U8): Bool

type _BothEq is (_IRefEq ref & _IValEq ref)

class _Two[A, B]
  let pair: (A, B)
  new create(a: A, b: B) => pair = (consume a, consume b)

class _Field
  let x: (_Ref ref | _Box val) = _Ref

  fun this_view(): U8 =>
    x.m()

primitive _Rejected
  fun call(x: (_Ref val | _Box val)): U8 =>
    x.m()

  fun pattern(x: (_Ref val | _Box val), y: U8): Bool =>
    match y | x => true else false end

  fun capability[A: (_Box val | _Ref #read)](x: A): U8 =>
    x.m()

  fun viewpoint[A: (_Ref ref | _Box val)](x: _Two[A, U8] box): U8 =>
    x.pair._1.m()

  fun consumed[A: (_Box #any | _Ref #share)](x: A): U8 =>
    (consume x).m()

  fun recovered[A: (_Ref ref | _Box val), B: Any #any](h: _Two[A, B] iso): U8
  =>
    let q = (consume h).pair._1
    q.m()

  fun intersection(x: (_IRef box & _IVal box)): U8 =>
    x.m()

  // _IRef accepts the call, so the details explain the whole type.
  fun no_member(x: ((_Both & _IVal ref) | _Box val)): U8 =>
    x.m()

  fun no_member_of_pattern(x: ((_BothEq & _IValEq ref) | _Box val), y: U8)
    : Bool
  =>
    match y | x => true else false end

  // _INoM has no m, so the union has none, and the error names _IRef.
  fun no_method[A: ((_IVal box | _INoM box) & _IRef box)](x: A): U8 =>
    x.m()

  // No type argument can be a _Ref val, so that one isn't the reason.
  fun skipped[A: ((_Ref val | _Box tag) & (_Box tag | _Box val))](x: A): U8 =>
    x.m()

  // A member that can't call m and that no type argument can be.
  fun skipped_member[A: ((_IRef iso | _IVal trn) & (_IVal ref | _IRef #any))](
    x: _Two[A, U8] box)
    : U8
  =>
    x.pair._1.m()

  // A capability in a set that can't call m and that no type argument can have.
  fun skipped_capability[
    A: ((_IRef val | _IBox #any) & (_Ref val | _Ref #alias))](
    x: _Two[A, U8] box)
    : U8
  =>
    x.pair._1.m()

actor Main
  new create(env: Env) => None
