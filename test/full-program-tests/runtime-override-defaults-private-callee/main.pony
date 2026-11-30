// Builtin F64.sqrt calls the private constructor F64._nan(). A
// runtime_override_defaults body that reaches it must compile.
actor Main
  new create(env: Env) =>
    None

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    F64(4).sqrt()
