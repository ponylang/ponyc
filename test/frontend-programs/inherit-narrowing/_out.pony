primitive _P
  fun apply(env: Env, label: String, s: String) =>
    env.out.print(label + ": " + s)
