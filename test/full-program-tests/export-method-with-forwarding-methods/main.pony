// C has to get a type's own version of a method. ponyc also makes versions for
// calls through a supertype, and in each group those have another signature.
// Each group has several names, because the order in which ponyc goes over the
// versions depends on the name.
use @call_result_n[U64](x: U8)
use @call_result_get[U64](x: U8)
use @call_result_apply[U64](x: U8)
use @call_result_f[U64](x: U8)
use @call_result_size[U64](x: U8)
use @call_result_value[U64](x: U8)
use @call_partial_n[U64](x: U8)
use @call_partial_get[U64](x: U8)
use @call_partial_apply[U64](x: U8)
use @call_partial_f[U64](x: U8)
use @call_partial_size[U64](x: U8)
use @call_partial_value[U64](x: U8)
use @call_member_n[U64](x: U8)
use @call_member_get[U64](x: U8)
use @call_member_apply[U64](x: U8)
use @call_member_f[U64](x: U8)
use @call_member_size[U64](x: U8)
use @call_member_value[U64](x: U8)
use @call_parameter_n[U64](x: Any val)
use @call_parameter_get[U64](x: Any val)
use @call_parameter_apply[U64](x: Any val)
use @call_parameter_f[U64](x: Any val)
use @call_parameter_size[U64](x: Any val)
use @call_parameter_value[U64](x: Any val)

// The result through T is a pointer.
trait val T
  fun n(x: U8): Any val
  fun get(x: U8): Any val
  fun apply(x: U8): Any val
  fun f(x: U8): Any val
  fun size(x: U8): Any val
  fun value(x: U8): Any val

primitive \c_api\ Results is T
  fun n(x: U8): U64 => Numbers.big(x)
  fun get(x: U8): U64 => Numbers.big(x)
  fun apply(x: U8): U64 => Numbers.big(x)
  fun f(x: U8): U64 => Numbers.big(x)
  fun size(x: U8): U64 => Numbers.big(x)
  fun value(x: U8): U64 => Numbers.big(x)

// These are partial, and the ones of NotPartial aren't. ponyc doesn't export a
// partial method, so C can link only to the ones of NotPartial.
trait val P
  fun n(x: U8): U64 ?
  fun get(x: U8): U64 ?
  fun apply(x: U8): U64 ?
  fun f(x: U8): U64 ?
  fun size(x: U8): U64 ?
  fun value(x: U8): U64 ?

primitive \c_api\ NotPartial is P
  fun n(x: U8): U64 => Numbers.big(x)
  fun get(x: U8): U64 => Numbers.big(x)
  fun apply(x: U8): U64 => Numbers.big(x)
  fun f(x: U8): U64 => Numbers.big(x)
  fun size(x: U8): U64 => Numbers.big(x)
  fun value(x: U8): U64 => Numbers.big(x)

// The parameter through Q is a number, and the one of Parameters is a pointer.
trait val Q
  fun n(x: U64): U64
  fun get(x: U64): U64
  fun apply(x: U64): U64
  fun f(x: U64): U64
  fun size(x: U64): U64
  fun value(x: U64): U64

primitive \c_api\ Parameters is Q
  fun n(x: Any val): U64 => Numbers.from_any(x)
  fun get(x: Any val): U64 => Numbers.from_any(x)
  fun apply(x: Any val): U64 => Numbers.from_any(x)
  fun f(x: Any val): U64 => Numbers.from_any(x)
  fun size(x: Any val): U64 => Numbers.from_any(x)
  fun value(x: Any val): U64 => Numbers.from_any(x)

// Member has no trait. Its supertype is the union in `through_supertypes`.
primitive \c_api\ Member
  fun n(x: U8): U64 => Numbers.big(x)
  fun get(x: U8): U64 => Numbers.big(x)
  fun apply(x: U8): U64 => Numbers.big(x)
  fun f(x: U8): U64 => Numbers.big(x)
  fun size(x: U8): U64 => Numbers.big(x)
  fun value(x: U8): U64 => Numbers.big(x)

primitive OtherMember
  fun n(x: U8): Any val => None
  fun get(x: U8): Any val => None
  fun apply(x: U8): Any val => None
  fun f(x: U8): Any val => None
  fun size(x: U8): Any val => None
  fun value(x: U8): Any val => None

primitive Numbers
  fun big(x: U8): U64 => 0x1234567890 + x.u64()

  fun from_any(x: Any val): U64 =>
    match x
    | let n: U64 => n
    else 0
    end

  fun is_big(result: Any val, x: U8): Bool =>
    match result
    | let n: U64 => n == big(x)
    else false
    end

actor Main
  new create(env: Env) =>
    if through_supertypes() and results() and not_partial() and parameters() and
      member()
    then
      env.exitcode(1)
    end

  fun through_supertypes(): Bool =>
    let t: T = Results
    let p: P = NotPartial
    let q: Q = Parameters
    let u: (Member | OtherMember) = Member

    Numbers.is_big(t.n(1), 1) and Numbers.is_big(u.n(1), 1) and
      (q.n(Numbers.big(1)) == Numbers.big(1)) and
    Numbers.is_big(t.get(1), 1) and Numbers.is_big(u.get(1), 1) and
      (q.get(Numbers.big(1)) == Numbers.big(1)) and
    Numbers.is_big(t.apply(1), 1) and Numbers.is_big(u.apply(1), 1) and
      (q.apply(Numbers.big(1)) == Numbers.big(1)) and
    Numbers.is_big(t.f(1), 1) and Numbers.is_big(u.f(1), 1) and
      (q.f(Numbers.big(1)) == Numbers.big(1)) and
    Numbers.is_big(t.size(1), 1) and Numbers.is_big(u.size(1), 1) and
      (q.size(Numbers.big(1)) == Numbers.big(1)) and
    Numbers.is_big(t.value(1), 1) and Numbers.is_big(u.value(1), 1) and
      (q.value(Numbers.big(1)) == Numbers.big(1)) and
      try
        Numbers.is_big(p.n(1)?, 1) and
        Numbers.is_big(p.get(1)?, 1) and
        Numbers.is_big(p.apply(1)?, 1) and
        Numbers.is_big(p.f(1)?, 1) and
        Numbers.is_big(p.size(1)?, 1) and
        Numbers.is_big(p.value(1)?, 1)
      else
        false
      end

  fun results(): Bool =>
    (@call_result_n(2) == Numbers.big(2)) and
    (@call_result_get(2) == Numbers.big(2)) and
    (@call_result_apply(2) == Numbers.big(2)) and
    (@call_result_f(2) == Numbers.big(2)) and
    (@call_result_size(2) == Numbers.big(2)) and
    (@call_result_value(2) == Numbers.big(2))

  fun not_partial(): Bool =>
    (@call_partial_n(2) == Numbers.big(2)) and
    (@call_partial_get(2) == Numbers.big(2)) and
    (@call_partial_apply(2) == Numbers.big(2)) and
    (@call_partial_f(2) == Numbers.big(2)) and
    (@call_partial_size(2) == Numbers.big(2)) and
    (@call_partial_value(2) == Numbers.big(2))

  fun member(): Bool =>
    (@call_member_n(2) == Numbers.big(2)) and
    (@call_member_get(2) == Numbers.big(2)) and
    (@call_member_apply(2) == Numbers.big(2)) and
    (@call_member_f(2) == Numbers.big(2)) and
    (@call_member_size(2) == Numbers.big(2)) and
    (@call_member_value(2) == Numbers.big(2))

  fun parameters(): Bool =>
    let x: Any val = Numbers.big(2)
    (@call_parameter_n(x) == Numbers.big(2)) and
    (@call_parameter_get(x) == Numbers.big(2)) and
    (@call_parameter_apply(x) == Numbers.big(2)) and
    (@call_parameter_f(x) == Numbers.big(2)) and
    (@call_parameter_size(x) == Numbers.big(2)) and
    (@call_parameter_value(x) == Numbers.big(2))
