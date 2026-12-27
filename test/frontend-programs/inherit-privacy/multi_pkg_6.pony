use l = "lib3"

primitive P02Run
  fun apply(env: Env) => _P(env,
    "privacy-default-argument-private-type-first-called-from-main",
    l.P02Pub.f().string())
