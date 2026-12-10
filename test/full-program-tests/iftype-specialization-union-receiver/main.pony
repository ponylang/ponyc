use @pony_exitcode[None](code: I32)

// A call through a union or intersection receiver runs the specialization
// that the object's own type selects, whatever the other members select.

primitive P1
  fun f[M: Any val](): U8 iftype M <: U8 => 1
  fun f[M: Any val](): (U8 | String) => 0

primitive P2
  fun f[M: Any val](): String iftype M <: U8 => "two"
  fun f[M: Any val](): (U8 | String) => 0

class Q1[X: Any val]
  fun g(): U8 iftype X <: U8 => 1
  fun g(): (U8 | String) => 0

class Q2[X: Any val]
  fun g(): String iftype X <: U8 => "two"
  fun g(): (U8 | String) => 0

interface val I
  fun h[M: Any val](): U8 iftype M <: U8
  fun h[M: Any val](): (U8 | String)

interface val J
  fun j(): U8

primitive R
  fun h[M: Any val](): U8 iftype M <: U8 => 7
  fun h[M: Any val](): (U8 | String) => "d"
  fun j(): U8 => 0

primitive Generic[X: Any val]
  fun apply(q: (Q1[X] | Q2[X])): (U8 | String) =>
    q.g()

primitive Is
  fun u8(x: (U8 | String), expected: U8): Bool =>
    match x
    | let n: U8 => n == expected
    else false
    end

  fun string(x: (U8 | String), expected: String): Bool =>
    match x
    | let s: String => s == expected
    else false
    end

actor Main
  new create(env: Env) =>
    let p1: (P1 | P2) = P1
    let p2: (P1 | P2) = P2
    let r: (I & J) = R

    let ok =
      Is.u8(p1.f[U8](), 1) and
      Is.string(p2.f[U8](), "two") and
      Is.u8(p2.f[U16](), 0) and
      Is.u8(Generic[U8](Q1[U8]), 1) and
      Is.string(Generic[U8](Q2[U8]), "two") and
      Is.u8(Generic[U16](Q2[U16]), 0) and
      Is.u8(r.h[U8](), 7) and
      Is.string(r.h[U16](), "d")

    @pony_exitcode(if ok then 0 else 1 end)
