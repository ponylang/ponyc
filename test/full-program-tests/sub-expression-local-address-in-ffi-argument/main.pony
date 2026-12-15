use @pony_exitcode[None](code: I32)
use @memcmp[I32](
  a: Pointer[(U64, U64, U64, U64)] tag,
  b: Pointer[(U64, U64, U64, U64)] tag,
  n: USize)
use @frexp[F64](value: F64, exponent: Pointer[U32])

actor Main
  new create(env: Env) =>
    // Each argument declares a local and passes its address. The call reads
    // both locals after the arguments' scopes end.
    let n = env.args.size().u64()
    let same =
      @memcmp(
        var a: (U64, U64, U64, U64) = (n, n + 1, n + 2, n + 3); addressof a,
        var b: (U64, U64, U64, U64) = (n, n + 1, n + 2, n + 3); addressof b,
        USize(32))
    let differ =
      @memcmp(
        var a: (U64, U64, U64, U64) = (n, n + 1, n + 2, n + 3); addressof a,
        var b: (U64, U64, U64, U64) = (n + 1, n, n, n); addressof b,
        USize(32))

    // The call writes the local through the pointer.
    let mantissa = @frexp(8.0, var e: U32 = 0; addressof e)

    if (same == 0) and (differ != 0) and (mantissa == 0.5) then
      @pony_exitcode(1)
    end
