use @pony_exitcode[None](code: I32)

// In each subtype, an iftype specialization comes before the one that matches
// a supertype specialization. Wherever that earlier specialization runs, the
// supertype selects a specialization whose signature the earlier one
// satisfies.

trait val Inherited
  fun f[M: Any val, N: Any val](): (U8 | String) iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

primitive InheritsGroup is Inherited

trait val Ordered
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8
  fun f[M: Any val, N: Any val](): String iftype N <: U16
  fun f[M: Any val, N: Any val](): (U8 | String)

primitive AndGuardFirst is Ordered
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 and N <: U16 => 7
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): String iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

primitive TupleGuardFirst is Ordered
  fun f[M: Any val, N: Any val](): U8 iftype (M, N) <: (U8, U16) => 8
  fun f[M: Any val, N: Any val](): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](): String iftype N <: U16 => "n"
  fun f[M: Any val, N: Any val](): (U8 | String) => 0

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
    let inherited: Inherited = InheritsGroup
    let and_first: Ordered = AndGuardFirst
    let tuple_first: Ordered = TupleGuardFirst

    let ok =
      Is.string(inherited.f[U8, U16](), "n") and
      Is.u8(inherited.f[U8, U32](), 42) and
      Is.u8(and_first.f[U8, U16](), 7) and
      Is.u8(tuple_first.f[U8, U16](), 8) and
      Is.string(and_first.f[U32, U16](), "n") and
      Is.string(tuple_first.f[U32, U16](), "n")

    @pony_exitcode(if ok then 0 else 1 end)
