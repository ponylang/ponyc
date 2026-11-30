// The builtin number operators and a recursive primitive function form call
// cycles. A runtime_override_defaults body that reaches them must compile.
primitive Countdown
  fun apply(n: U32): U32 =>
    if n == 0 then 0 else apply(n - 1) end

actor Main
  new create(env: Env) =>
    None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponynoyield = U32(1) == 1
    rto.ponymaxthreads = Countdown(U32(3).min(2)) + 1
