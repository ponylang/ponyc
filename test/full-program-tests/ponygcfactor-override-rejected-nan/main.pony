// The runtime rejects a NaN RuntimeOptions.ponygcfactor.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponygcfactor = F64.from_bits(0x7FF8_0000_0000_0000)
