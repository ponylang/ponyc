// A flight recorder buffer size whose rounded-up allocation can't fit in a
// size_t is rejected before the program starts, when set through
// RuntimeOptions as on the command line.
actor Main
  new create(env: Env) =>
    env.out.print("started")

  fun @runtime_override_defaults(rto: RuntimeOptions) =>
    rto.ponytracingflightrecorderbuffer = USize.max_value()
