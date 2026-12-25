// Casting an unconstrained type parameter with `as` checks the runtime
// capability against the exact target type. With `Foo val` or `Box[Foo val]`,
// these casts raise `error` at runtime instead of producing `Foo iso`,
// `Foo trn`, or `Box[Foo iso]`; with `Foo iso`, `Foo trn`, `Box[Foo iso]`, and
// `U32`, the casts succeed.
class Foo
  var n: U64 = 0

class Box[X]
  var v: X
  new create(v': X) => v = consume v'

primitive Casts
  fun consumed_iso[T](x: T): Bool =>
    try
      ((consume x) as Foo iso).n = 1
      true
    else
      false
    end

  fun consumed_union[T](x: T): U64 =>
    try
      match (consume x) as (Foo iso | U32)
      | let u: U32 => u.u64()
      | let _: Foo tag => 2
      end
    else
      0
    end

  fun consumed_iso_eph[T](x: T): U64 =>
    try
      let f: Foo iso = (consume x) as Foo iso^
      f.n = 3
      f.n
    else
      0
    end

  fun unconsumed_iso[T](x: T): Bool =>
    try
      (x as Foo iso).n = 4
      true
    else
      false
    end

  fun unconsumed_trn[T](x: T): Bool =>
    try
      (x as Foo trn).n = 5
      true
    else
      false
    end

  fun consumed_trn[T](x: T): Bool =>
    try
      ((consume x) as Foo trn).n = 6
      true
    else
      false
    end

  fun consumed_trn_eph[T](x: T): U64 =>
    try
      let f: Foo trn = (consume x) as Foo trn^
      f.n = 7
      f.n
    else
      0
    end

  fun consumed_tuple_iso[T](x: T): U64 =>
    try
      (let f: Foo iso, let u: U32) = (consume x) as (Foo iso^, U32)
      f.n = u.u64()
      f.n
    else
      0
    end

  fun consumed_generic_iso[T](x: T): Bool =>
    try
      ((consume x) as Box[Foo iso] ref).v.n = 9
      true
    else
      false
    end

actor Main
  new create(env: Env) =>
    let v: Foo val = Foo
    let bv: Box[Foo val] = Box[Foo val](v)
    let c1_val = Casts.consumed_iso[Foo val](v)
    let c1_iso = Casts.consumed_iso[Foo iso](recover iso Foo end)
    let c2_val = Casts.consumed_union[Foo val](v)
    let c2_u32 = Casts.consumed_union[U32](42)
    let c2_iso = Casts.consumed_union[Foo iso](recover iso Foo end)
    let c3_val = Casts.consumed_iso_eph[Foo val](v)
    let c3_iso = Casts.consumed_iso_eph[Foo iso](recover iso Foo end)
    let c4_val = Casts.unconsumed_iso[Foo val](v)
    let c4_iso = Casts.unconsumed_iso[Foo iso](recover iso Foo end)
    let c5_val = Casts.unconsumed_trn[Foo val](v)
    let c5_trn = Casts.unconsumed_trn[Foo trn](recover trn Foo end)
    let c6_val = Casts.consumed_trn[Foo val](v)
    let c6_trn = Casts.consumed_trn[Foo trn](recover trn Foo end)
    let c7_val = Casts.consumed_trn_eph[Foo val](v)
    let c7_trn = Casts.consumed_trn_eph[Foo trn](recover trn Foo end)
    let c8_val = Casts.consumed_tuple_iso[(Foo val, U32)]((v, 8))
    let c8_iso = Casts.consumed_tuple_iso[(Foo iso, U32)](
      (recover iso Foo end, 8))
    let c9_val = Casts.consumed_generic_iso[Box[Foo val]](bv)
    let c9_iso = Casts.consumed_generic_iso[Box[Foo iso]](
      Box[Foo iso](recover iso Foo end))

    env.out.print("c1: " + c1_val.string() + " " + c1_iso.string())
    env.out.print("c2: " + c2_val.string() + " " + c2_u32.string() + " " +
      c2_iso.string())
    env.out.print("c3: " + c3_val.string() + " " + c3_iso.string())
    env.out.print("c4: " + c4_val.string() + " " + c4_iso.string())
    env.out.print("c5: " + c5_val.string() + " " + c5_trn.string())
    env.out.print("c6: " + c6_val.string() + " " + c6_trn.string())
    env.out.print("c7: " + c7_val.string() + " " + c7_trn.string())
    env.out.print("c8: " + c8_val.string() + " " + c8_iso.string())
    env.out.print("c9: " + c9_val.string() + " " + c9_iso.string())
    env.out.print("val.n: " + v.n.string())
